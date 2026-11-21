// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/facet/gmsh_facet.hpp"

#include <BRepTools.hxx>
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

namespace cad2dagmc {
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

void skip_ints(std::istream& in, std::size_t count) {
  for (std::size_t k = 0; k < count; ++k) { int tmp = 0; in >> tmp; }
}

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
    std::vector<FacetSurface>& surfaces) {
  std::vector<std::uint32_t> remap(raw_nodes.size(),
                                   std::numeric_limits<std::uint32_t>::max());
  std::vector<Vec3> compact;
  for (auto& s : surfaces) {
    for (auto& t : s.tris) {
      for (int k = 0; k < 3; ++k) {
        const std::uint32_t old_idx = t[static_cast<std::size_t>(k)];
        if (remap[old_idx] == std::numeric_limits<std::uint32_t>::max()) {
          remap[old_idx] = static_cast<std::uint32_t>(compact.size());
          compact.push_back(raw_nodes[old_idx]);
        }
        t[static_cast<std::size_t>(k)] = remap[old_idx];
      }
    }
  }
  return compact;
}

Status run_gmsh_process(const std::string& gmsh_bin,
                        const std::filesystem::path& work_dir,
                        const std::filesystem::path& geo_path,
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
    char* const argv[] = {const_cast<char*>(gmsh_bin.c_str()), const_cast<char*>("-v"),
                          const_cast<char*>("2"), const_cast<char*>("-nopopup"),
                          const_cast<char*>(geo_name.c_str()), nullptr};
    ::execvp(gmsh_bin.c_str(), argv);
    _exit(127);
  }
  ::close(pipefd[1]);
  int status = 0;
  while (true) {
    if (cancel.is_cancelled()) {
      ::kill(pid, SIGTERM); ::waitpid(pid, &status, 0); ::close(pipefd[0]);
      return Status::err(ErrorCode::Cancelled, "Gmsh meshing cancelled");
    }
    if (::waitpid(pid, &status, WNOHANG) != 0) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  char buf[2048];
  for (ssize_t n = 0; (n = ::read(pipefd[0], buf, sizeof(buf))) > 0;) out_log.append(buf, static_cast<std::size_t>(n));
  ::close(pipefd[0]);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    return Status::err(ErrorCode::FacetingError, "Gmsh exited with error: " + out_log);
  }
  return Status::ok();
}

}  // namespace

std::string find_gmsh_executable() {
  if (const char* env_bin = std::getenv("CAD2DAGMC_GMSH_BIN")) {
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
                                  const FacetingSpec& spec) {
  const double diag = std::max(1e-6, model.bbox().diagonal());
  const double ang = std::clamp(spec.angular_deg > 0.0 ? spec.angular_deg : 15.0,
                                1.0, 60.0);
  const int pts_per_circle = std::max(12, static_cast<int>(std::lround(360.0 / ang)));

  double global_max = spec.max_mesh_size;
  if (global_max <= 0.0) {
    // Derive an upper bound when user specifies only deflection/preset.
    const double defl = (spec.deflection > 0.0) ? spec.deflection : diag * 0.002;
    global_max = std::clamp(std::sqrt(std::max(1e-9, defl) * diag) * 0.5,
                            diag * 0.005, diag * 0.15);
  }
  double global_min = (spec.min_mesh_size > 0.0) ? spec.min_mesh_size : (global_max * 0.05);
  if (global_min > global_max) global_min = global_max;

  std::ostringstream out;
  out << std::setprecision(12);
  out << "SetFactory(\"OpenCASCADE\");\n";
  out << "Merge \"" << brep_filename << "\";\n";
  out << "Mesh.Algorithm = 6;\n";
  out << "Mesh.MeshSizeFromCurvature = " << pts_per_circle << ";\n";
  out << "Mesh.MeshSizeMin = " << global_min << ";\n";
  out << "Mesh.MeshSizeMax = " << global_max << ";\n";

  // Apply local per-volume and per-surface mesh size limits using BBox fields.
  std::vector<int> box_fields;
  int field_id = 1;
  const double pad = std::max(1e-5, diag * 1e-5);
  auto add_box_override = [&](const BBox& box, const FacetingOverride& ov) {
    if (ov.max_mesh_size <= 0.0 && ov.min_mesh_size <= 0.0) return;
    const double vin = (ov.max_mesh_size > 0.0) ? ov.max_mesh_size : ov.min_mesh_size;
    out << "Field[" << field_id << "] = Box;\n";
    out << "Field[" << field_id << "].VIn = " << vin << ";\n";
    out << "Field[" << field_id << "].VOut = " << global_max << ";\n";
    out << "Field[" << field_id << "].XMin = " << (box.lo.x - pad) << ";\n";
    out << "Field[" << field_id << "].YMin = " << (box.lo.y - pad) << ";\n";
    out << "Field[" << field_id << "].ZMin = " << (box.lo.z - pad) << ";\n";
    out << "Field[" << field_id << "].XMax = " << (box.hi.x + pad) << ";\n";
    out << "Field[" << field_id << "].YMax = " << (box.hi.y + pad) << ";\n";
    out << "Field[" << field_id << "].ZMax = " << (box.hi.z + pad) << ";\n";
    box_fields.push_back(field_id++);
  };

  for (const auto& [vid, ov] : spec.per_volume) {
    if (const auto* v = model.find_volume(vid)) add_box_override(v->bbox, ov);
  }
  for (const auto& [sid, ov] : spec.per_surface) {
    if (const auto* s = model.find_surface(sid)) add_box_override(s->bbox, ov);
  }
  if (!box_fields.empty()) {
    out << "Field[" << field_id << "] = Min;\n";
    out << "Field[" << field_id << "].FieldsList = {";
    for (std::size_t i = 0; i < box_fields.size(); ++i) {
      if (i > 0) out << ", ";
      out << box_fields[i];
    }
    out << "};\n";
    out << "Background Field = " << field_id << ";\n";
  }

  out << "Mesh 2;\n";
  out << "Mesh.MshFileVersion = 4.1;\n";
  out << "Mesh.Binary = 0;\n";
  out << "Save \"" << msh_filename << "\";\n";
  return out.str();
}

Result<GmshMshData> parse_gmsh_msh4(std::string_view msh_path) {
  std::ifstream in{std::string(msh_path)};
  if (!in) {
    return Result<GmshMshData>::err(ErrorCode::IoError,
                                    "Cannot open Gmsh .msh file: " + std::string(msh_path));
  }

  GmshMshData data;
  std::unordered_map<std::uint64_t, std::uint32_t> node_map;
  std::unordered_map<int, std::size_t> surf_idx_by_tag;

  std::string line;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    if (line.back() == '\r') line.pop_back();

    if (line == "$MeshFormat") {
      double ver = 0.0;
      int ftype = 0, dsize = 0;
      if (!(in >> ver >> ftype >> dsize) || ftype != 0 || ver < 4.0) {
        return Result<GmshMshData>::err(
            ErrorCode::UnsupportedFormat,
            "Expected ASCII Gmsh .msh v4.x format");
      }
      std::getline(in, line);
    } else if (line == "$Entities") {
      std::size_t np = 0, nc = 0, ns = 0, nv = 0;
      if (!(in >> np >> nc >> ns >> nv)) {
        return Result<GmshMshData>::err(ErrorCode::IoError, "Malformed $Entities header");
      }
      for (std::size_t i = 0; i < np; ++i) {
        int tag = 0; double x = 0, y = 0, z = 0; std::size_t nphys = 0;
        in >> tag >> x >> y >> z >> nphys;
        skip_ints(in, nphys);
      }
      for (std::size_t i = 0; i < nc; ++i) {
        int tag = 0; double x0, y0, z0, x1, y1, z1; std::size_t nphys = 0, nb = 0;
        in >> tag >> x0 >> y0 >> z0 >> x1 >> y1 >> z1 >> nphys;
        skip_ints(in, nphys);
        in >> nb;
        skip_ints(in, nb);
      }
      for (std::size_t i = 0; i < ns; ++i) {
        GmshSurfaceEntity s; std::size_t nphys = 0, nb = 0;
        in >> s.tag >> s.bbox.lo.x >> s.bbox.lo.y >> s.bbox.lo.z
           >> s.bbox.hi.x >> s.bbox.hi.y >> s.bbox.hi.z >> nphys;
        skip_ints(in, nphys);
        in >> nb;
        skip_ints(in, nb);
        surf_idx_by_tag[s.tag] = data.surfaces.size();
        data.surfaces.push_back(std::move(s));
      }
      for (std::size_t i = 0; i < nv; ++i) {
        GmshVolumeEntity v; std::size_t nphys = 0, nb = 0;
        in >> v.tag >> v.bbox.lo.x >> v.bbox.lo.y >> v.bbox.lo.z
           >> v.bbox.hi.x >> v.bbox.hi.y >> v.bbox.hi.z >> nphys;
        skip_ints(in, nphys);
        in >> nb;
        v.surface_tags.resize(nb);
        for (std::size_t k = 0; k < nb; ++k) { in >> v.surface_tags[k]; v.surface_tags[k] = std::abs(v.surface_tags[k]); }
        data.volumes.push_back(std::move(v));
      }
      std::getline(in, line);
    } else if (line == "$Nodes") {
      std::size_t nblocks = 0, ntotal = 0;
      std::uint64_t mintag = 0, maxtag = 0;
      if (!(in >> nblocks >> ntotal >> mintag >> maxtag)) {
        return Result<GmshMshData>::err(ErrorCode::IoError, "Malformed $Nodes header");
      }
      data.nodes.reserve(ntotal);
      for (std::size_t b = 0; b < nblocks; ++b) {
        int dim = 0, tag = 0, param = 0;
        std::size_t n_in = 0;
        in >> dim >> tag >> param >> n_in;
        std::vector<std::uint64_t> tags(n_in);
        for (std::size_t i = 0; i < n_in; ++i) in >> tags[i];
        for (std::size_t i = 0; i < n_in; ++i) {
          Vec3 pt{};
          in >> pt.x >> pt.y >> pt.z;
          for (int p = 0; p < (param ? dim : 0); ++p) {
            double uv = 0.0;
            in >> uv;
          }
          node_map[tags[i]] = static_cast<std::uint32_t>(data.nodes.size());
          data.nodes.push_back(pt);
        }
      }
      std::getline(in, line);
    } else if (line == "$Elements") {
      std::size_t nblocks = 0, ntotal = 0;
      std::uint64_t mintag = 0, maxtag = 0;
      if (!(in >> nblocks >> ntotal >> mintag >> maxtag)) {
        return Result<GmshMshData>::err(ErrorCode::IoError, "Malformed $Elements header");
      }
      for (std::size_t b = 0; b < nblocks; ++b) {
        int dim = 0, tag = 0, etype = 0;
        std::size_t n_in = 0;
        in >> dim >> tag >> etype >> n_in;
        std::string rest;
        std::getline(in, rest);  // finish block header line
        for (std::size_t i = 0; i < n_in; ++i) {
          std::getline(in, rest);
          if (dim == 2 && etype == 2) {
            auto it = surf_idx_by_tag.find(tag);
            if (it == surf_idx_by_tag.end()) {
              surf_idx_by_tag[tag] = data.surfaces.size();
              data.surfaces.push_back(GmshSurfaceEntity{tag, {}, {}});
              it = surf_idx_by_tag.find(tag);
            }
            std::istringstream ess(rest);
            std::uint64_t etag = 0, n0 = 0, n1 = 0, n2 = 0;
            if (ess >> etag >> n0 >> n1 >> n2) {
              const auto i0 = node_map.find(n0);
              const auto i1 = node_map.find(n1);
              const auto i2 = node_map.find(n2);
              if (i0 != node_map.end() && i1 != node_map.end() && i2 != node_map.end()) {
                data.surfaces[it->second].tris.push_back(
                    {i0->second, i1->second, i2->second});
              }
            }
          }
        }
      }
    }
  }

  if (data.nodes.empty() || data.surfaces.empty()) {
    return Result<GmshMshData>::err(ErrorCode::FacetingError,
                                    "Gmsh .msh contains no surface triangles");
  }
  return Result<GmshMshData>::ok(std::move(data));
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
      const double bdiff = bbox_max_corner_diff(gs.bbox, ms.bbox) / diag;
      const double marea = surface_tris_area(msh.nodes, ms.tris);
      const double adiff = (gs.area > 1e-12)
                               ? std::abs(marea - gs.area) / gs.area
                               : std::abs(marea);
      const double score = bdiff * 100.0 + adiff;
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

  out.nodes = compact_referenced_nodes(msh.nodes, out.surfaces);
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
      ("cad2dagmc_gmsh_" + std::to_string(::getpid()) + "_" +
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

  if (!BRepTools::Write(model.compound(), brep_path.string().c_str())) {
    return Result<FacetModel>::err(ErrorCode::IoError,
                                   "Failed to export B-Rep for Gmsh");
  }

  {
    std::ofstream geo_out(geo_path);
    if (!geo_out) {
      return Result<FacetModel>::err(ErrorCode::IoError,
                                     "Failed to write Gmsh .geo script");
    }
    geo_out << build_gmsh_geo_script("model.brep", "mesh.msh", model, spec);
  }

  std::string gmsh_log;
  Status rst = run_gmsh_process(gmsh_bin, tmp.dir, geo_path, spec.cancel, gmsh_log);
  if (rst.is_err()) {
    return Result<FacetModel>::err(rst.error().code, rst.error().message);
  }

  auto msh_res = parse_gmsh_msh4(msh_path.string());
  if (msh_res.is_err()) {
    return Result<FacetModel>::err(msh_res.error().code, msh_res.error().message);
  }
  return build_facet_model_from_gmsh_msh(model, msh_res.value());
}

}  // namespace cad2dagmc
