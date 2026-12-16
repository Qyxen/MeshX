// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/facet/gmsh_facet.hpp"
#include "meshx/core/logger.hpp"

#include <BRepTools.hxx>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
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
  bool keep = false;
  ~TempDirGuard() {
    if (!dir.empty() && !keep) {
      std::error_code ec;
      std::filesystem::remove_all(dir, ec);
    }
  }
};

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

int resolve_gmsh_threads(const FacetingSpec& spec) {
  if (!spec.parallel) return 1;
  if (const char* raw = std::getenv("MESHX_GMSH_THREADS")) {
    char* end = nullptr;
    const long requested = std::strtol(raw, &end, 10);
    if (end != raw && *end == '\0' && requested > 0) {
      return static_cast<int>(std::clamp(requested, 1L, 64L));
    }
  }
  if (spec.gmsh_threads > 0) {
    return std::clamp(spec.gmsh_threads, 1, 64);
  }
  const unsigned hw = std::thread::hardware_concurrency();
  return static_cast<int>(std::clamp(hw > 0 ? std::min(hw, 4U) : 2U, 1U, 4U));
}

void emit_mt_fallback_warn(const ProgressSink& progress, std::string_view reason) {
  const std::string msg = std::string(reason) + "; switching to single-threaded 2D meshing (MaxNumThreads2D=1).";
  Logger{}.warn(msg);
  report_progress(progress, 0.5, msg);
}

std::size_t count_model_open_edges(const FacetModel& model) {
  std::size_t total = 0;
  for (std::uint32_t vi = 0; vi < model.volumes.size(); ++vi) total += count_volume_open_edges(model, vi);
  return total;
}

}  // namespace

namespace detail {
void emit_gmsh_sizing_fields(std::ostringstream& out, const geom::Model& model, const FacetingSpec& spec,
                             const GmshSizingPlan& plan, bool safe_fallback);
}  // namespace detail

std::string build_gmsh_geo_script(const std::string& brep_filename, const std::string& msh_filename,
                                  const geom::Model& model, const FacetingSpec& spec,
                                  bool safe_fallback, bool single_thread_2d) {
  const double ang = std::clamp(spec.angular_deg > 0.0 ? spec.angular_deg : 15.0, 1.0, 60.0);
  const int pts_per_circle = std::max(12, static_cast<int>(std::lround(360.0 / ang)));
  const int nthreads = safe_fallback ? 1 : resolve_gmsh_threads(spec);
  const int threads_2d = (safe_fallback || single_thread_2d) ? 1 : nthreads;
  const GmshSizingPlan plan = plan_gmsh_sizing(model, spec);

  std::ostringstream out;
  out << std::setprecision(12);
  out << "General.Terminal = 1;\nGeneral.Verbosity = 3;\n"
      << "SetFactory(\"OpenCASCADE\");\nGeneral.NumThreads = " << nthreads << ";\n"
      << "Mesh.MaxNumThreads1D = 1;\nMesh.MaxNumThreads2D = " << threads_2d
      << ";\nMesh.MaxNumThreads3D = " << nthreads << ";\nMerge \"" << brep_filename << "\";\n";
  int alg2d = safe_fallback ? (model.surfaces().size() > 24 ? 5 : 1)
                            : (spec.gmsh_algorithm_2d > 0 ? spec.gmsh_algorithm_2d : 5);
  if (!safe_fallback && !spec.regions.empty() && alg2d == 6) alg2d = 5;
  const int alg3d = safe_fallback ? 1 : (spec.gmsh_algorithm_3d > 0 ? spec.gmsh_algorithm_3d : 10);
  const int switch_on_fail = (alg2d == 6 || (alg2d == 5 && (spec.generate_volume_tets || model.surfaces().size() > 24))) ? 0 : 1;
  out << "Mesh.Algorithm = " << alg2d << ";\nMesh.AlgorithmSwitchOnFailure = " << switch_on_fail << ";\n"
      << "Mesh.LcIntegrationPrecision = " << (safe_fallback ? "2e-3" : "1e-3") << ";\n"
      << "Mesh.MeshSizeFromCurvature = " << ((safe_fallback || !spec.curvature_sizing) ? 0 : pts_per_circle) << ";\n"
      << "Mesh.MeshSizeExtendFromBoundary = " << ((spec.size_gradation > 0.0) ? 1 : 0) << ";\n"
      << "Mesh.MeshSizeMin = " << plan.global_min << ";\nMesh.MeshSizeMax = " << plan.global_max << ";\n"
      << "Mesh.ElementOrder = " << (spec.element_order == 2 ? 2 : 1) << ";\n";
  if (spec.element_order == 2 && spec.fast_order2) out << "Mesh.SecondOrderLinear = 1;\n";
  if (!safe_fallback && spec.optimize_mesh && spec.regions.empty() && spec.generate_volume_tets) {
    out << "Mesh.Smoothing = " << ((alg3d == 4 || plan.has_ultra_thin) ? 1 : 5) << ";\n";
  }
  if (!safe_fallback && spec.generate_volume_tets && spec.optimize_mesh) {
    const char* opt_thr = plan.all_ultra_thin ? "0.01" : (plan.has_ultra_thin ? "0.05" : (alg3d == 1 ? "0.25" : "0.2"));
    out << "Mesh.Optimize = 1;\nMesh.OptimizeThreshold = " << opt_thr << ";\n";
  }
  detail::emit_gmsh_sizing_fields(out, model, spec, plan, safe_fallback);
  if (spec.generate_volume_tets) out << "Mesh.Algorithm3D = " << alg3d << ";\nMesh 3;\n";
  else out << "Mesh 2;\n";
  out << "Mesh.MshFileVersion = 4.1;\nMesh.Binary = 1;\nSave \"" << msh_filename << "\";\n";
  return out.str();
}

Result<FacetModel> build_facet_model_from_gmsh_msh(const geom::Model& model,
                                                   GmshMshData msh) {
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
  for (std::size_t mi = 0; mi < msh.surfaces.size(); ++mi) msh_areas[mi] = surface_tris_area(msh.nodes, msh.surfaces[mi].tris);

  // Match each geom::Model surface to a unique Gmsh surface entity (OCCT tag then BBox+area).
  std::vector<bool> used(msh.surfaces.size(), false);
  std::vector<std::size_t> gmsh_for_geom(g_surfs.size(), std::numeric_limits<std::size_t>::max());
  const double diag = std::max(1e-6, model.bbox().diagonal());
  std::unordered_map<int, std::size_t> msh_by_tag;
  msh_by_tag.reserve(msh.surfaces.size());
  for (std::size_t mi = 0; mi < msh.surfaces.size(); ++mi) msh_by_tag[msh.surfaces[mi].tag] = mi;

  for (std::size_t gi = 0; gi < g_surfs.size(); ++gi) {
    const int occt_tag = model.face_map().FindIndex(model.face_shape(g_surfs[gi].id));
    if (occt_tag <= 0) continue;
    const auto it = msh_by_tag.find(occt_tag);
    if (it == msh_by_tag.end() || used[it->second]) continue;
    if (bbox_max_corner_diff(g_surfs[gi].bbox, msh.surfaces[it->second].bbox) <= 0.1 * diag) {
      used[it->second] = true;
      gmsh_for_geom[gi] = it->second;
    }
  }

  for (std::size_t gi = 0; gi < g_surfs.size(); ++gi) {
    if (gmsh_for_geom[gi] != std::numeric_limits<std::size_t>::max()) continue;
    const geom::SurfaceInfo& gs = g_surfs[gi];
    std::size_t best_mi = std::numeric_limits<std::size_t>::max();
    double best_score = std::numeric_limits<double>::infinity();
    for (std::size_t mi = 0; mi < msh.surfaces.size(); ++mi) {
      if (used[mi]) continue;
      const auto& ms = msh.surfaces[mi];
      const double bdiff_score = (bbox_max_corner_diff(gs.bbox, ms.bbox) / diag) * 100.0;
      if (bdiff_score >= best_score) continue;
      const double marea = msh_areas[mi];
      const double adiff = (gs.area > 1e-12) ? std::abs(marea - gs.area) / gs.area : std::abs(marea);
      const double score = bdiff_score + adiff;
      if (score < best_score) { best_score = score; best_mi = mi; }
    }
    if (best_mi == std::numeric_limits<std::size_t>::max())
      return Result<FacetModel>::err(ErrorCode::FacetingError, "Failed to match Gmsh surfaces to CAD topology");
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
    fs.tris = std::move(msh.surfaces[gmsh_for_geom[si]].tris);
    fs.tri6 = std::move(msh.surfaces[gmsh_for_geom[si]].tri6);
    fs.fwd_vol = find_vol_idx(gs.fwd_vol);
    fs.rev_vol = find_vol_idx(gs.rev_vol);
    if (fs.fwd_vol >= 0 && static_cast<std::size_t>(fs.fwd_vol) < out.volumes.size())
      out.volumes[static_cast<std::size_t>(fs.fwd_vol)].surf_indices.push_back(static_cast<std::uint32_t>(si));
    if (fs.rev_vol >= 0 && fs.rev_vol != fs.fwd_vol && static_cast<std::size_t>(fs.rev_vol) < out.volumes.size())
      out.volumes[static_cast<std::size_t>(fs.rev_vol)].surf_indices.push_back(static_cast<std::uint32_t>(si));
  }

  // Match volume tets from Gmsh dim=3 entities back onto CAD volumes (exact tag, then surface overlap).
  std::vector<bool> vol_used(msh.volumes.size(), false);
  std::unordered_map<int, std::size_t> msh_vol_by_tag;
  for (std::size_t mv = 0; mv < msh.volumes.size(); ++mv) msh_vol_by_tag[msh.volumes[mv].tag] = mv;
  for (std::size_t vi = 0; vi < g_vols.size(); ++vi) {
    if (msh.volumes.empty()) break;
    const int occt_vtag = model.solid_map().FindIndex(model.solid_shape(g_vols[vi].id));
    if (occt_vtag > 0) {
      const auto vit = msh_vol_by_tag.find(occt_vtag);
      if (vit != msh_vol_by_tag.end() && !vol_used[vit->second] &&
          bbox_max_corner_diff(g_vols[vi].bbox, msh.volumes[vit->second].bbox) <= 0.1 * diag) {
        vol_used[vit->second] = true;
        out.volumes[vi].tets = std::move(msh.volumes[vit->second].tets);
        out.volumes[vi].tet10 = std::move(msh.volumes[vit->second].tet10);
        continue;
      }
    }
    std::set<int> expected_gmsh_stags;
    for (std::uint32_t si : out.volumes[vi].surf_indices) expected_gmsh_stags.insert(msh.surfaces[gmsh_for_geom[si]].tag);
    std::size_t best_mv = std::numeric_limits<std::size_t>::max();
    double best_vscore = std::numeric_limits<double>::infinity();
    for (std::size_t mv = 0; mv < msh.volumes.size(); ++mv) {
      if (vol_used[mv]) continue;
      int shared = 0;
      for (int st : msh.volumes[mv].surface_tags) if (expected_gmsh_stags.count(st) != 0) ++shared;
      const double score = (bbox_max_corner_diff(g_vols[vi].bbox, msh.volumes[mv].bbox) / diag) * 100.0 - static_cast<double>(shared);
      if (score < best_vscore) { best_vscore = score; best_mv = mv; }
    }
    if (best_mv != std::numeric_limits<std::size_t>::max()) {
      vol_used[best_mv] = true;
      out.volumes[vi].tets = std::move(msh.volumes[best_mv].tets);
      out.volumes[vi].tet10 = std::move(msh.volumes[best_mv].tet10);
    }
  }

  out.elem_order = (!out.volumes.empty() && !out.volumes[0].tet10.empty()) ? 2 : 1;
  // Gmsh node indices already form the shared surface/tet numbering. Move the
  // array instead of compacting into a second full-size coordinate buffer.
  out.nodes = std::move(msh.nodes);
  return Result<FacetModel>::ok(std::move(out));
}

Result<FacetModel> facet_gmsh_subprocess(const geom::Model& model, const FacetingSpec& spec) {
  const std::string gmsh_bin = find_gmsh_executable(spec.preferred_gmsh_dir);
  if (gmsh_bin.empty()) {
    return Result<FacetModel>::err(ErrorCode::FacetingError,
        "Gmsh executable not found. Configure a Conda env with 'gmsh' in Preferences -> Python & Env, or install 'gmsh'.");
  }
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  TempDirGuard tmp{std::filesystem::temp_directory_path() /
                   ("meshx_gmsh_" + std::to_string(::getpid()) + "_" + std::to_string(stamp))};
  std::error_code ec;
  std::filesystem::create_directories(tmp.dir, ec);
  if (ec) return Result<FacetModel>::err(ErrorCode::IoError, "Failed to create Gmsh temp working directory");

  const std::filesystem::path brep_path = tmp.dir / "model.brep", geo_path = tmp.dir / "mesh.geo", msh_path = tmp.dir / "mesh.msh";
  if (!BRepTools::Write(model.compound(), brep_path.string().c_str(),
                        Standard_False, Standard_False, TopTools_FormatVersion_CURRENT)) {
    return Result<FacetModel>::err(ErrorCode::IoError, "Failed to export B-Rep for Gmsh");
  }

  std::vector<VolumeId> partial_empty_vols;
  std::string partial_empty_names;
  const int eff_timeout = detail::resolve_gmsh_timeout_sec(spec.gmsh_timeout_sec);
  const auto t_start = std::chrono::steady_clock::now();
  const int total_budget_sec = (eff_timeout > 0) ? std::max(eff_timeout * 4, 240) : 0;
  auto rem_timeout_sec = [&](int cap) -> int {
    if (eff_timeout <= 0) return 0;
    const auto used = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - t_start).count();
    const int left = static_cast<int>(total_budget_sec - used);
    return (left <= 1) ? -1 : std::min(cap, left);
  };
  auto run_and_parse = [&](const FacetingSpec& active_spec, bool safe_fallback,
                           bool single_thread_2d, int threads, double plo, double phi,
                           std::string_view stage, std::string& out_log, int call_to = 0) -> Result<FacetModel> {
    std::error_code rm_ec;
    std::filesystem::remove(msh_path, rm_ec);
    std::ofstream geo_out(geo_path);
    if (!geo_out) return Result<FacetModel>::err(ErrorCode::IoError, "Failed to write Gmsh .geo script");
    geo_out << build_gmsh_geo_script("model.brep", "mesh.msh", model, active_spec, safe_fallback, single_thread_2d);
    geo_out.close();
    const int to = (call_to > 0) ? call_to : eff_timeout;
    Status st = detail::run_gmsh_process(gmsh_bin, tmp.dir, geo_path, threads, spec.cancel, out_log,
                                         spec.progress, plo, phi, stage, active_spec.generate_volume_tets, to);
    if (st.is_err()) return Result<FacetModel>::err(st.error().code, st.error().message);
    auto msh_res = parse_gmsh_msh4(msh_path.string());
    if (msh_res.is_err()) return Result<FacetModel>::err(msh_res.error().code, msh_res.error().message);
    std::size_t msh_nonempty = 0, msh_total = msh_res.value().volumes.size();
    for (const auto& mv : msh_res.value().volumes) if (!mv.tets.empty() || !mv.tet10.empty()) ++msh_nonempty;
    auto built = build_facet_model_from_gmsh_msh(model, std::move(msh_res.value()));
    if (built.is_ok() && active_spec.generate_volume_tets && !model.volumes().empty()) {
      std::size_t empty_vols = 0; std::string empty_names;
      std::vector<VolumeId> empty_ids;
      for (std::size_t i = 0; i < built.value().volumes.size(); ++i) {
        const auto& v = built.value().volumes[i];
        if (!v.tets.empty() || !v.tet10.empty()) continue;
        if (empty_vols < 4) empty_names += (empty_names.empty() ? "" : ", ") + ("#" + std::to_string(v.global_id) + (v.name.empty() ? "" : " " + v.name));
        if (i < model.volumes().size()) empty_ids.push_back(model.volumes()[i].id);
        ++empty_vols;
      }
      if (empty_vols > 0 || total_tetrahedra(built.value()) == 0) {
        if (msh_nonempty > 0 && !empty_ids.empty() && empty_ids.size() < model.volumes().size()) {
          partial_empty_vols = std::move(empty_ids);
          partial_empty_names = empty_names;
        }
        return Result<FacetModel>::err(ErrorCode::FacetingError,
            "Gmsh generated 0 tetrahedra in " + std::to_string(empty_vols) + " volume(s) [" + empty_names +
            "; msh=" + std::to_string(msh_nonempty) + "/" + std::to_string(msh_total) + "] despite volume_tets=true");
      }
    }
    return built;
  };
  auto is_plc_failure = [](const std::string& log) {
    return log.find("PLC Error") != std::string::npos || log.find("Invalid boundary mesh") != std::string::npos || log.find("No elements in volume") != std::string::npos;
  };
  const bool keep_tmp = std::getenv("MESHX_KEEP_GMSH_TMP") != nullptr;
  const int nthreads = resolve_gmsh_threads(spec);
  std::string gmsh_log;
  auto res = run_and_parse(spec, false, false, nthreads, 0.12, (nthreads > 1) ? 0.50 : 0.90, nthreads > 1 ? "Gmsh (multi-threaded)" : "Gmsh", gmsh_log);
  if (res.is_ok()) {
    if (nthreads > 1) {
      const std::size_t open_edges = count_model_open_edges(res.value());
      if (open_edges > 0 && rem_timeout_sec(eff_timeout) >= 0) {
        emit_mt_fallback_warn(spec.progress, "Multi-threaded Gmsh 2D meshing is not possible safely for this geometry (" + std::to_string(open_edges) + " open boundary half-edge(s))");
        std::string st_log;
        auto st_res = run_and_parse(spec, false, true, nthreads, 0.50, 0.92, "Single-thread 2D", st_log, rem_timeout_sec(eff_timeout));
        if (st_res.is_ok() && count_model_open_edges(st_res.value()) <= open_edges) return st_res;
      }
    }
    return res;
  }
  if (res.error().code == ErrorCode::Cancelled) return res;
  std::string last_log = gmsh_log, first_gmsh_err;
  bool plc_seen = is_plc_failure(last_log) || res.error().message.find("0 tetrahedra") != std::string::npos;
  bool intersecting_seen = last_log.find("Intersecting elements") != std::string::npos;
  auto last_err = res.error();
  auto record_err_line = [&](const std::string& log, const std::string& fb) {
    std::istringstream iss(log);
    for (std::string l; std::getline(iss, l);) {
      if (l.find("Error") != std::string::npos || l.find("PLC Error") != std::string::npos) {
        if (first_gmsh_err.empty()) first_gmsh_err = l;
        return l;
      }
    }
    if (first_gmsh_err.empty()) first_gmsh_err = fb;
    return fb;
  };
  record_err_line(last_log, last_err.message);
  auto run_retry = [&](const FacetingSpec& s, bool safe, bool st2d, int thr, double plo, double phi, std::string_view stage, Result<FacetModel>& out) -> bool {
    const int to = rem_timeout_sec(eff_timeout);
    if (to < 0) return false;
    std::string log;
    out = run_and_parse(s, safe, st2d, thr, plo, phi, stage, log, to);
    if (!log.empty()) {
      plc_seen = plc_seen || is_plc_failure(log);
      intersecting_seen = intersecting_seen || log.find("Intersecting elements") != std::string::npos;
      last_log = std::move(log);
    }
    if (out.is_err()) {
      last_err = out.error();
      plc_seen = plc_seen || last_err.message.find("0 tetrahedra") != std::string::npos;
      record_err_line(last_log, last_err.message);
    }
    return out.is_ok() || out.error().code == ErrorCode::Cancelled;
  };

  Result<FacetModel> fb_res = Result<FacetModel>::err(last_err.code, last_err.message);
  auto netgen_missing = [&] { return last_log.find("requires Netgen") != std::string::npos; };
  auto timed_out = [&] { return last_err.message.find("timed out") != std::string::npos; };
  auto brief_err = [&] {
    std::string m = record_err_line(last_log, last_err.message);
    if (m.size() > 72) m.resize(72);
    return m;
  };
  FacetingSpec retry_spec = spec;
  if (timed_out() && spec.gmsh_algorithm_2d == 6) {
    Logger{}.warn("Gmsh 2D Frontal-Delaunay timed out; retrying Delaunay 2D (Algorithm=5).");
    retry_spec.gmsh_algorithm_2d = 5;
    if (run_retry(retry_spec, false, true, nthreads, 0.50, 0.86, "Retry Delaunay 2D (after timeout)", fb_res)) return fb_res;
  }
  if (timed_out() && spec.generate_volume_tets && retry_spec.gmsh_algorithm_3d == 4) {
    Logger{}.warn("Gmsh Frontal 3D timed out; retrying HXT 3D (Algorithm3D=10).");
    retry_spec.gmsh_algorithm_2d = 5; retry_spec.gmsh_algorithm_3d = 10; retry_spec.optimize_mesh = false;
    if (run_retry(retry_spec, false, true, nthreads, 0.55, 0.90, "Retry HXT 3D (after timeout)", fb_res)) return fb_res;
  }
  if (nthreads > 1 && !netgen_missing() && partial_empty_vols.empty() && !timed_out()) {
    emit_mt_fallback_warn(spec.progress, "Multi-threaded Gmsh meshing failed (" + brief_err() + ")");
    if (run_retry(retry_spec, false, true, nthreads, 0.50, 0.85, "Single-thread 2D", fb_res)) return fb_res;
  }
  if (plc_seen && spec.generate_volume_tets && spec.gmsh_algorithm_3d == 10 && !netgen_missing()) {
    Logger{}.warn("Gmsh HXT 3D failed (" + brief_err() + "); retrying Frontal 3D (Algorithm3D=4).");
    retry_spec.gmsh_algorithm_3d = 4;
    if (run_retry(retry_spec, false, true, nthreads, 0.55, 0.88, "Retry Frontal 3D [" + brief_err() + "]", fb_res)) return fb_res;
    if (netgen_missing()) retry_spec.gmsh_algorithm_3d = spec.gmsh_algorithm_3d;
  }
  if (retry_spec.gmsh_algorithm_2d != 6 && !netgen_missing() && partial_empty_vols.empty()) {
    retry_spec.gmsh_algorithm_2d = 6;
    if (run_retry(retry_spec, false, true, nthreads, 0.60, 0.90, "Retry Frontal-Delaunay 2D [" + brief_err() + "]", fb_res)) return fb_res;
  } else if (retry_spec.gmsh_algorithm_2d == 6 && partial_empty_vols.empty()) {
    retry_spec.gmsh_algorithm_2d = 5;
    if (run_retry(retry_spec, false, true, nthreads, 0.60, 0.90, "Retry Delaunay 2D [" + brief_err() + "]", fb_res)) return fb_res;
  }
  if (!partial_empty_vols.empty() && spec.generate_volume_tets) {
    if (intersecting_seen) {
      Logger{}.warn("Self-intersecting boundary faces on [" + partial_empty_names + "]; trying HXT 3D with Delaunay 2D.");
      if (retry_spec.gmsh_algorithm_3d != 10) {
        FacetingSpec hs = retry_spec; hs.gmsh_algorithm_2d = 5; hs.gmsh_algorithm_3d = 10;
        if (run_retry(hs, false, true, nthreads, 0.62, 0.92, "Retry HXT 3D (intersecting boundary)", fb_res)) return fb_res;
      }
      tmp.keep = keep_tmp;
      return Result<FacetModel>::err(last_err.code,
          "Self-intersecting boundary faces in " + partial_empty_names + " (" + last_err.message + ")");
    }
    const GmshSizingPlan base_plan = plan_gmsh_sizing(model, spec);
    std::unordered_map<std::uint64_t, double> vol_area;
    for (const auto& s : model.surfaces()) {
      if (s.fwd_vol.valid()) vol_area[s.fwd_vol.value] += s.area;
      if (s.rev_vol.valid() && s.rev_vol != s.fwd_vol) vol_area[s.rev_vol.value] += s.area;
    }
    FacetingSpec ts = retry_spec;
    ts.gmsh_algorithm_2d = 5;  // Delaunay 2D avoids Frontal-Delaunay stalls on periodic BSplines
    ts.angular_deg = std::clamp((spec.angular_deg > 0.0 ? spec.angular_deg : 15.0) * 0.65, 4.0, 10.0);
    if (ts.gmsh_algorithm_3d == 4 && netgen_missing()) ts.gmsh_algorithm_3d = 1;
    auto refine_pass = [&](double mult, double cap, double plo, double phi, const std::string& label) -> bool {
      for (const auto& vid : partial_empty_vols) {
        const geom::VolumeInfo* vi = nullptr;
        for (const auto& v : model.volumes()) if (v.id == vid) { vi = &v; break; }
        if (!vi) continue;
        const double area = vol_area[vid.value], thick = (area > 0.0 && vi->volume > 0.0) ? (2.0 * vi->volume / area) : 0.0;
        double mx = std::clamp((thick > 0.0) ? thick * mult : vi->bbox.diagonal() * 0.02,
                               std::max(1.0, base_plan.global_min * 0.6), std::min(base_plan.global_max * 0.5, cap));
        if (auto it = ts.per_volume.find(vid); it != ts.per_volume.end() && it->second.max_mesh_size > 0.0)
          mx = std::max(1.0, std::min(mx, it->second.max_mesh_size * 0.6));
        ts.per_volume[vid] = {0.0, 0.0, std::max(base_plan.global_min * 0.5, mx * 0.35), mx};
      }
      return run_retry(ts, false, true, nthreads, plo, phi, label, fb_res);
    };
    Logger{}.warn("Refining empty volume(s) [" + partial_empty_names + "] with targeted sizing.");
    if (refine_pass(1.25, 9.0, 0.56, 0.88, "Refining empty volume(s) [" + partial_empty_names + "]")) return fb_res;
    if (!partial_empty_vols.empty() && !intersecting_seen) {
      ts.angular_deg = std::min(ts.angular_deg, 8.0);
      if (refine_pass(0.75, 5.5, 0.61, 0.91, "Tightening empty volume(s) [" + partial_empty_names + "]")) return fb_res;
    }
    if (!partial_empty_vols.empty() && ts.gmsh_algorithm_3d == 4) {
      ts.gmsh_algorithm_3d = 10;
      if (run_retry(ts, false, true, nthreads, 0.64, 0.93, "Retry HXT 3D (refined) [" + brief_err() + "]", fb_res)) return fb_res;
    }
  }
  if (spec.generate_volume_tets && retry_spec.gmsh_algorithm_3d == 4 && retry_spec.optimize_mesh && !netgen_missing() && !intersecting_seen) {
    auto noopt = retry_spec; noopt.optimize_mesh = false;
    if (run_retry(noopt, false, true, nthreads, 0.65, 0.92, "Retry Frontal 3D no-opt [" + brief_err() + "]", fb_res)) return fb_res;
  }
  if (spec.generate_volume_tets && retry_spec.gmsh_algorithm_3d != 1) {
    Logger{}.warn("Gmsh 3D algorithm (" + std::to_string(retry_spec.gmsh_algorithm_3d) + ") failed (" + brief_err() + "); retrying Delaunay 3D.");
    retry_spec.gmsh_algorithm_2d = 5; retry_spec.gmsh_algorithm_3d = 1;
    if (run_retry(retry_spec, false, true, nthreads, 0.67, 0.93, "Retry Delaunay 3D [" + brief_err() + "]", fb_res)) return fb_res;
  }
  if (plc_seen && !intersecting_seen && !timed_out() && spec.generate_volume_tets) {
    const GmshSizingPlan base_plan = plan_gmsh_sizing(model, spec);
    FacetingSpec fine = retry_spec; fine.gmsh_algorithm_2d = 5;
    fine.angular_deg = std::clamp((spec.angular_deg > 0.0 ? spec.angular_deg : 15.0) * 0.65, 4.0, 10.0);
    fine.max_mesh_size = base_plan.global_max * 0.55;
    fine.min_mesh_size = std::min(fine.min_mesh_size, fine.max_mesh_size * 0.25);
    for (int alg3 : {4, 1}) {
      if (alg3 == 4 && netgen_missing()) continue;
      fine.gmsh_algorithm_3d = alg3;
      const char* tag = (alg3 == 4) ? "Retry finer curvature [" : "Retry finer Delaunay 3D [";
      if (run_retry(fine, false, true, nthreads, alg3 == 4 ? 0.70 : 0.75, alg3 == 4 ? 0.95 : 0.97,
                    std::string(tag) + brief_err() + "]", fb_res)) return fb_res;
    }
    tmp.keep = keep_tmp;
    return Result<FacetModel>::err(last_err.code, last_err.message + " [gmsh=" + gmsh_bin + "; " + first_gmsh_err + " / " + brief_err() + "]");
  }
  if (!timed_out() && !intersecting_seen &&
      run_retry(retry_spec, true, true, 1, 0.70, 0.95, "Gmsh safe fallback [" + brief_err() + "]", fb_res)) return fb_res;
  tmp.keep = keep_tmp;
  return Result<FacetModel>::err(last_err.code, last_err.message + " [gmsh=" + gmsh_bin + "; " + first_gmsh_err + "]");
}

}  // namespace meshx
