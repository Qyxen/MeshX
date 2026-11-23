// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/facet/gmsh_facet.hpp"

#include <BRepTools.hxx>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <thread>

namespace meshx {
namespace {

struct TempDirGuard {
  std::filesystem::path dir;
  ~TempDirGuard() {
    if (!dir.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(dir, ec);
    }
  }
};

bool is_executable_file(const std::filesystem::path& p) {
  std::error_code ec;
  return !p.empty() && std::filesystem::is_regular_file(p, ec) &&
         ::access(p.c_str(), X_OK) == 0;
}

double bbox_max_corner_diff(const BBox& a, const BBox& b) {
  const Vec3 dlo = a.lo - b.lo;
  const Vec3 dhi = a.hi - b.hi;
  return std::max({std::abs(dlo.x), std::abs(dlo.y), std::abs(dlo.z),
                   std::abs(dhi.x), std::abs(dhi.y), std::abs(dhi.z)});
}

double surface_tris_area(const std::vector<Vec3>& nodes,
                         const std::vector<std::array<std::uint32_t, 3>>& tris) {
  double total = 0.0;
  for (const auto& t : tris) {
    const Vec3 ab = nodes[t[1]] - nodes[t[0]];
    const Vec3 ac = nodes[t[2]] - nodes[t[0]];
    total += 0.5 * length(cross(ab, ac));
  }
  return total;
}

std::vector<Vec3> compact_referenced_nodes(
    const std::vector<Vec3>& raw_nodes,
    std::vector<FacetSurface>& surfaces,
    std::vector<FacetVolume>& volumes) {
  std::vector<std::uint32_t> remap(raw_nodes.size(),
                                   std::numeric_limits<std::uint32_t>::max());
  std::vector<Vec3> compact;
  auto remap_idx = [&](std::uint32_t old_idx) -> std::uint32_t {
    if (remap[old_idx] == std::numeric_limits<std::uint32_t>::max()) {
      remap[old_idx] = static_cast<std::uint32_t>(compact.size());
      compact.push_back(raw_nodes[old_idx]);
    }
    return remap[old_idx];
  };
  // Compact surface vertices first [0..N_surf) so H5M and 3D volume tets share indices 1-to-1.
  for (auto& s : surfaces) {
    for (auto& t : s.tris) for (int k = 0; k < 3; ++k) t[k] = remap_idx(t[k]);
    for (auto& t6 : s.tri6) for (int k = 0; k < 6; ++k) t6[k] = remap_idx(t6[k]);
  }
  for (auto& v : volumes) {
    for (auto& tet : v.tets) for (int k = 0; k < 4; ++k) tet[k] = remap_idx(tet[k]);
    for (auto& tet10 : v.tet10) for (int k = 0; k < 10; ++k) tet10[k] = remap_idx(tet10[k]);
  }
  return compact;
}

int resolve_gmsh_threads(const FacetingSpec& spec) {
  if (!spec.parallel) return 1;
  const unsigned hw = std::thread::hardware_concurrency();
  return static_cast<int>(std::clamp(hw > 0 ? hw : 4U, 1U, 64U));
}

Status run_gmsh_process(const std::string& gmsh_bin,
                        const std::filesystem::path& work_dir,
                        const std::filesystem::path& geo_path,
                        int num_threads,
                        const CancelToken& cancel,
                        std::string& out_log) {
  int pipefd[2]{-1, -1};
  if (::pipe(pipefd) != 0) return Status::err(ErrorCode::FacetingError, "Failed to create pipe for gmsh");
  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(pipefd[0]); ::close(pipefd[1]);
    return Status::err(ErrorCode::FacetingError, "Failed to fork gmsh process");
  }
  if (pid == 0) {
    ::close(pipefd[0]); ::dup2(pipefd[1], STDOUT_FILENO); ::dup2(pipefd[1], STDERR_FILENO); ::close(pipefd[1]);
    if (::chdir(work_dir.c_str()) != 0) _exit(127);
    std::string geo_name = geo_path.filename().string();
    std::string nt_str = std::to_string(std::max(1, num_threads));
    char* const argv[] = {const_cast<char*>(gmsh_bin.c_str()),
                          const_cast<char*>(geo_name.c_str()),
                          const_cast<char*>("-nt"),
                          const_cast<char*>(nt_str.c_str()),
                          const_cast<char*>("-v"),
                          const_cast<char*>("1"),
                          const_cast<char*>("-nopopup"),
                          const_cast<char*>("-"),
                          nullptr};
    ::execvp(gmsh_bin.c_str(), argv);
    _exit(127);
  }
  ::close(pipefd[1]);
  ::fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
  int status = 0;
  char buf[2048];
  auto drain_pipe = [&] {
    for (ssize_t n = 0; (n = ::read(pipefd[0], buf, sizeof(buf))) > 0;) {
      out_log.append(buf, static_cast<std::size_t>(n));
    }
  };
  while (true) {
    drain_pipe();
    if (cancel.is_cancelled()) {
      ::kill(pid, SIGTERM); ::waitpid(pid, &status, 0); drain_pipe(); ::close(pipefd[0]);
      return Status::err(ErrorCode::Cancelled, "Gmsh meshing cancelled");
    }
    if (::waitpid(pid, &status, WNOHANG) != 0) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
  }
  drain_pipe();
  ::close(pipefd[0]);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    return Status::err(ErrorCode::FacetingError, "Gmsh exited with error: " + out_log);
  }
  return Status::ok();
}

}  // namespace

std::string find_gmsh_executable() {
  if (const char* env_bin = std::getenv("MESHX_GMSH_BIN")) {
    if (is_executable_file(env_bin)) return env_bin;
  }
  for (const char* candidate : {"/usr/bin/gmsh", "/usr/local/bin/gmsh"}) {
    if (is_executable_file(candidate)) return candidate;
  }
  if (const char* path_env = std::getenv("PATH")) {
    std::stringstream ss(path_env);
    std::string dir;
    while (std::getline(ss, dir, ':')) {
      const std::filesystem::path p = std::filesystem::path(dir) / "gmsh";
      if (is_executable_file(p)) return p.string();
    }
  }
  return {};
}

bool is_gmsh_available() { return !find_gmsh_executable().empty(); }

std::string build_gmsh_geo_script(const std::string& brep_filename,
                                  const std::string& msh_filename,
                                  const geom::Model& model,
                                  const FacetingSpec& spec,
                                  bool safe_fallback) {
  const double diag = std::max(1e-6, model.bbox().diagonal());
  const double ang = std::clamp(spec.angular_deg > 0.0 ? spec.angular_deg : 15.0,
                                1.0, 60.0);
  const int pts_per_circle = std::max(12, static_cast<int>(std::lround(360.0 / ang)));
  const int nthreads = safe_fallback ? 1 : resolve_gmsh_threads(spec);

  double global_max = spec.max_mesh_size;
  if (global_max <= 0.0) {
    // Derive a balanced upper bound when only deflection/preset is given so flat
    // CAD faces are not over-subdivided while curvature sizing handles curved regions.
    const double defl = (spec.deflection > 0.0) ? spec.deflection : diag * 0.002;
    global_max = std::clamp(std::sqrt(std::max(1e-9, defl) * diag) * 2.0,
                            diag * 0.025, diag * 0.25);
  }
  double global_min = (spec.min_mesh_size > 0.0) ? spec.min_mesh_size : (global_max * 0.15);
  auto tighten_min = [&](const FacetingOverride& ov) {
    if (ov.min_mesh_size > 0.0) global_min = std::min(global_min, ov.min_mesh_size);
    if (ov.max_mesh_size > 0.0) global_min = std::min(global_min, ov.max_mesh_size * 0.5);
  };
  for (const auto& [_, ov] : spec.per_volume) tighten_min(ov);
  for (const auto& [_, ov] : spec.per_surface) tighten_min(ov);
  if (global_min > global_max) global_min = global_max;

  std::ostringstream out;
  out << std::setprecision(12);
  out << "SetFactory(\"OpenCASCADE\");\n";
  // Keep 1D/2D single-threaded so OCCT B-Rep evaluations stay thread-safe and
  // Mesh.AlgorithmSwitchOnFailure catches face failures instead of aborting OpenMP;
  // use all threads for pure-C++ 3D HXT tetrahedral meshing.
  out << "General.NumThreads = " << nthreads << ";\n";
  out << "Mesh.MaxNumThreads1D = 1;\n";
  out << "Mesh.MaxNumThreads2D = 1;\n";
  out << "Mesh.MaxNumThreads3D = " << nthreads << ";\n";
  out << "Merge \"" << brep_filename << "\";\n";
  const int alg2d = safe_fallback ? 1 : (spec.gmsh_algorithm_2d > 0 ? spec.gmsh_algorithm_2d : 5);
  out << "Mesh.Algorithm = " << alg2d << ";\n";
  out << "Mesh.AlgorithmSwitchOnFailure = 1;\n";
  out << "Mesh.LcIntegrationPrecision = " << (safe_fallback ? "1e-3" : "1e-4") << ";\n";
  out << "Mesh.MeshSizeFromCurvature = " << ((safe_fallback || !spec.curvature_sizing) ? 0 : pts_per_circle) << ";\n";
  out << "Mesh.MeshSizeExtendFromBoundary = " << ((spec.size_gradation > 0.0) ? 1 : 0) << ";\n";
  out << "Mesh.MeshSizeMin = " << global_min << ";\n";
  out << "Mesh.MeshSizeMax = " << global_max << ";\n";
  out << "Mesh.ElementOrder = " << (spec.element_order == 2 ? 2 : 1) << ";\n";
  if (spec.generate_volume_tets && spec.optimize_mesh) out << "Mesh.Optimize = 1;\n";

  // Entity-restricted sizing fields (Step F1.2) prevent bleed across nested shells.
  const double pad = std::max(1e-5, diag * 1e-5);
  int field_id = 1;
  bool has_fields = false;
  out << "c_fields() = {};\n";
  auto emit_restrict = [&](const char* kind_fn, const std::string& var, const BBox& box,
                           const FacetingOverride& ov, int mode) {
    if (ov.max_mesh_size <= 0.0 && ov.min_mesh_size <= 0.0) return;
    has_fields = true;
    const double vin = (ov.max_mesh_size > 0.0) ? ov.max_mesh_size : ov.min_mesh_size;
    out << var << "() = " << kind_fn << " In BoundingBox{" << (box.lo.x - pad) << ", "
        << (box.lo.y - pad) << ", " << (box.lo.z - pad) << ", " << (box.hi.x + pad)
        << ", " << (box.hi.y + pad) << ", " << (box.hi.z + pad) << "};\n";
    out << "If (#" << var << "() > 0)\n";
    out << "  Field[" << field_id << "] = Constant;\n";
    out << "  Field[" << field_id << "].VIn = " << vin << ";\n";
    out << "  Field[" << field_id << "].VOut = " << global_max << ";\n";
    out << "  Field[" << (field_id + 1) << "] = Restrict;\n";
    out << "  Field[" << (field_id + 1) << "].InField = " << field_id << ";\n";
    if (mode == 3) {
      out << "  Field[" << (field_id + 1) << "].VolumesList = {" << var << "()};\n";
      out << "  Field[" << (field_id + 1) << "].SurfacesList = {Boundary{ Volume{" << var << "()}; }};\n";
      out << "  Field[" << (field_id + 1) << "].CurvesList = {Boundary{ Surface{Boundary{ Volume{" << var << "()}; }}; }};\n";
    } else if (mode == 2) {
      out << "  Field[" << (field_id + 1) << "].SurfacesList = {" << var << "()};\n";
      out << "  Field[" << (field_id + 1) << "].CurvesList = {Boundary{ Surface{" << var << "()}; }};\n";
    } else {
      out << "  Field[" << (field_id + 1) << "].CurvesList = {" << var << "()};\n";
    }
    out << "  c_fields() += {" << (field_id + 1) << "};\nEndIf\n";
    field_id += 2;
  };
  for (const auto& [vid, ov] : spec.per_volume) {
    if (const auto* v = model.find_volume(vid)) emit_restrict("Volume", "mv_" + std::to_string(field_id), v->bbox, ov, 3);
  }
  for (const auto& [sid, ov] : spec.per_surface) {
    if (const auto* s = model.find_surface(sid)) emit_restrict("Surface", "ms_" + std::to_string(field_id), s->bbox, ov, 2);
  }
  for (const auto& [cid, ov] : spec.per_curve) {
    for (const auto& c : model.curves()) if (c.id == cid) { emit_restrict("Curve", "mc_" + std::to_string(field_id), c.bbox, ov, 1); break; }
  }
  if (has_fields) {
    out << "If (#c_fields() > 0)\n  Field[" << field_id << "] = Min;\n  Field[" << field_id
        << "].FieldsList = {c_fields()};\n  Background Field = " << field_id << ";\nEndIf\n";
  }

  if (spec.generate_volume_tets) {
    const int alg3d = safe_fallback ? 1 : (spec.gmsh_algorithm_3d > 0 ? spec.gmsh_algorithm_3d : 10);
    out << "Mesh.Algorithm3D = " << alg3d << ";\n";
    out << "Mesh 3;\n";
  } else {
    out << "Mesh 2;\n";
  }
  out << "Mesh.MshFileVersion = 4.1;\n";
  out << "Mesh.Binary = 1;\n";
  out << "Save \"" << msh_filename << "\";\n";
  return out.str();
}

Result<FacetModel> build_facet_model_from_gmsh_msh(const geom::Model& model,
                                                   const GmshMshData& msh) {
  const auto& g_surfs = model.surfaces();
  const auto& g_vols = model.volumes();
  if (msh.surfaces.size() < g_surfs.size()) {
    return Result<FacetModel>::err(
        ErrorCode::FacetingError,
        "Gmsh surface count (" + std::to_string(msh.surfaces.size()) +
            ") is smaller than geometry surface count (" +
            std::to_string(g_surfs.size()) + ")");
  }

  // Precompute surface triangle areas once instead of inside the O(S^2) matching loop.
  std::vector<double> msh_areas(msh.surfaces.size(), 0.0);
  for (std::size_t mi = 0; mi < msh.surfaces.size(); ++mi) {
    msh_areas[mi] = surface_tris_area(msh.nodes, msh.surfaces[mi].tris);
  }

  // Match each geom::Model surface to a unique Gmsh surface entity by BBox + area.
  std::vector<bool> used(msh.surfaces.size(), false);
  std::vector<std::size_t> gmsh_for_geom(g_surfs.size(), 0);
  const double diag = std::max(1e-6, model.bbox().diagonal());

  for (std::size_t gi = 0; gi < g_surfs.size(); ++gi) {
    const geom::SurfaceInfo& gs = g_surfs[gi];
    std::size_t best_mi = std::numeric_limits<std::size_t>::max();
    double best_score = std::numeric_limits<double>::infinity();
    for (std::size_t mi = 0; mi < msh.surfaces.size(); ++mi) {
      if (used[mi]) continue;
      const auto& ms = msh.surfaces[mi];
      const double bdiff_score = (bbox_max_corner_diff(gs.bbox, ms.bbox) / diag) * 100.0;
      if (bdiff_score >= best_score) continue;
      const double marea = msh_areas[mi];
      const double adiff = (gs.area > 1e-12)
                               ? std::abs(marea - gs.area) / gs.area
                               : std::abs(marea);
      const double score = bdiff_score + adiff;
      if (score < best_score) {
        best_score = score;
        best_mi = mi;
      }
    }
    if (best_mi == std::numeric_limits<std::size_t>::max()) {
      return Result<FacetModel>::err(ErrorCode::FacetingError,
                                     "Failed to match Gmsh surfaces to CAD topology");
    }
    used[best_mi] = true;
    gmsh_for_geom[gi] = best_mi;
  }

  FacetModel out;
  out.faceting_tol = model.tolerances().deflection;
  out.geometry_resabs = model.tolerances().merge;
  out.volumes.resize(g_vols.size());
  std::unordered_map<std::uint32_t, std::int32_t> vol_idx_by_id;
  for (std::size_t vi = 0; vi < g_vols.size(); ++vi) {
    out.volumes[vi].global_id = g_vols[vi].id.value;
    out.volumes[vi].name = g_vols[vi].name;
    out.volumes[vi].material = g_vols[vi].material;
    vol_idx_by_id[g_vols[vi].id.value] = static_cast<std::int32_t>(vi);
  }

  auto find_vol_idx = [&](VolumeId id) -> std::int32_t {
    if (!id.valid()) return -1;
    const auto it = vol_idx_by_id.find(id.value);
    return (it != vol_idx_by_id.end()) ? it->second : -1;
  };

  out.surfaces.resize(g_surfs.size());
  for (std::size_t si = 0; si < g_surfs.size(); ++si) {
    const geom::SurfaceInfo& gs = g_surfs[si];
    FacetSurface& fs = out.surfaces[si];
    fs.global_id = gs.id.value;
    fs.bc = gs.bc;
    fs.tris = msh.surfaces[gmsh_for_geom[si]].tris;
    fs.tri6 = msh.surfaces[gmsh_for_geom[si]].tri6;
    fs.fwd_vol = find_vol_idx(gs.fwd_vol);
    fs.rev_vol = find_vol_idx(gs.rev_vol);
    if (fs.fwd_vol >= 0 && static_cast<std::size_t>(fs.fwd_vol) < out.volumes.size()) {
      out.volumes[static_cast<std::size_t>(fs.fwd_vol)].surf_indices.push_back(
          static_cast<std::uint32_t>(si));
    }
    if (fs.rev_vol >= 0 && fs.rev_vol != fs.fwd_vol &&
        static_cast<std::size_t>(fs.rev_vol) < out.volumes.size()) {
      out.volumes[static_cast<std::size_t>(fs.rev_vol)].surf_indices.push_back(
          static_cast<std::uint32_t>(si));
    }
  }

  // Match volume tets from Gmsh dim=3 entities back onto CAD volumes (BBox + surf overlap).
  std::vector<bool> vol_used(msh.volumes.size(), false);
  for (std::size_t vi = 0; vi < g_vols.size(); ++vi) {
    if (msh.volumes.empty()) break;
    std::set<int> expected_gmsh_stags;
    for (std::uint32_t si : out.volumes[vi].surf_indices) {
      expected_gmsh_stags.insert(msh.surfaces[gmsh_for_geom[si]].tag);
    }
    std::size_t best_mv = std::numeric_limits<std::size_t>::max();
    double best_vscore = std::numeric_limits<double>::infinity();
    for (std::size_t mv = 0; mv < msh.volumes.size(); ++mv) {
      if (vol_used[mv]) continue;
      int shared = 0;
      for (int st : msh.volumes[mv].surface_tags) {
        if (expected_gmsh_stags.count(st) != 0) ++shared;
      }
      const double bdiff = bbox_max_corner_diff(g_vols[vi].bbox, msh.volumes[mv].bbox) / diag;
      const double score = bdiff * 100.0 - static_cast<double>(shared);
      if (score < best_vscore) {
        best_vscore = score;
        best_mv = mv;
      }
    }
    if (best_mv != std::numeric_limits<std::size_t>::max()) {
      vol_used[best_mv] = true;
      out.volumes[vi].tets = msh.volumes[best_mv].tets;
      out.volumes[vi].tet10 = msh.volumes[best_mv].tet10;
    }
  }

  out.elem_order = (!out.volumes.empty() && !out.volumes[0].tet10.empty()) ? 2 : 1;
  out.nodes = compact_referenced_nodes(msh.nodes, out.surfaces, out.volumes);
  return Result<FacetModel>::ok(std::move(out));
}

Result<FacetModel> facet_gmsh_subprocess(const geom::Model& model,
                                         const FacetingSpec& spec) {
  const std::string gmsh_bin = find_gmsh_executable();
  if (gmsh_bin.empty()) {
    return Result<FacetModel>::err(
        ErrorCode::FacetingError,
        "Gmsh executable not found on PATH or /usr/bin/gmsh. Install 'gmsh' or "
        "use the 'occt' mesher.");
  }

  const auto stamp =
      std::chrono::steady_clock::now().time_since_epoch().count();
  TempDirGuard tmp{
      std::filesystem::temp_directory_path() /
      ("meshx_gmsh_" + std::to_string(::getpid()) + "_" +
       std::to_string(stamp))};
  std::error_code ec;
  std::filesystem::create_directories(tmp.dir, ec);
  if (ec) {
    return Result<FacetModel>::err(ErrorCode::IoError,
                                   "Failed to create Gmsh temp working directory");
  }

  const std::filesystem::path brep_path = tmp.dir / "model.brep";
  const std::filesystem::path geo_path = tmp.dir / "mesh.geo";
  const std::filesystem::path msh_path = tmp.dir / "mesh.msh";

  if (!BRepTools::Write(model.compound(), brep_path.string().c_str(),
                        Standard_False, Standard_False,
                        TopTools_FormatVersion_CURRENT)) {
    return Result<FacetModel>::err(ErrorCode::IoError,
                                   "Failed to export B-Rep for Gmsh");
  }

  auto write_geo = [&](bool safe_fallback) -> Status {
    std::ofstream geo_out(geo_path);
    if (!geo_out) {
      return Status::err(ErrorCode::IoError, "Failed to write Gmsh .geo script");
    }
    geo_out << build_gmsh_geo_script("model.brep", "mesh.msh", model, spec, safe_fallback);
    return Status::ok();
  };

  if (Status wst = write_geo(false); wst.is_err()) {
    return Result<FacetModel>::err(wst.error().code, wst.error().message);
  }

  std::string gmsh_log;
  Status rst = run_gmsh_process(gmsh_bin, tmp.dir, geo_path,
                                resolve_gmsh_threads(spec), spec.cancel, gmsh_log);
  if (rst.is_err() && rst.error().code != ErrorCode::Cancelled) {
    std::error_code rm_ec;
    std::filesystem::remove(msh_path, rm_ec);
    if (Status wst = write_geo(true); wst.is_err()) {
      return Result<FacetModel>::err(wst.error().code, wst.error().message);
    }
    std::string fallback_log;
    Status fb_rst = run_gmsh_process(gmsh_bin, tmp.dir, geo_path, 1, spec.cancel, fallback_log);
    if (fb_rst.is_err()) {
      return Result<FacetModel>::err(fb_rst.error().code, fb_rst.error().message);
    }
  } else if (rst.is_err()) {
    return Result<FacetModel>::err(rst.error().code, rst.error().message);
  }

  auto msh_res = parse_gmsh_msh4(msh_path.string());
  if (msh_res.is_err()) {
    return Result<FacetModel>::err(msh_res.error().code, msh_res.error().message);
  }
  return build_facet_model_from_gmsh_msh(model, msh_res.value());
}

}  // namespace meshx
