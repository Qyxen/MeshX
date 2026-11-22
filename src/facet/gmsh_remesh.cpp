// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/facet/gmsh_facet.hpp"

#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>

namespace cad2dagmc {
namespace {

struct RemeshTempGuard {
  std::filesystem::path dir;
  ~RemeshTempGuard() {
    if (!dir.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(dir, ec);
    }
  }
};

BBox facet_model_bbox(const FacetModel& mesh) {
  BBox b;
  for (const auto& s : mesh.surfaces) {
    for (const auto& t : s.tris) {
      b.expand(mesh.nodes[t[0]]); b.expand(mesh.nodes[t[1]]); b.expand(mesh.nodes[t[2]]);
    }
  }
  return b;
}

BBox volume_bbox_of(const FacetModel& mesh, std::size_t vi) {
  BBox b;
  for (std::uint32_t si : mesh.volumes[vi].surf_indices) {
    if (si >= mesh.surfaces.size()) continue;
    for (const auto& t : mesh.surfaces[si].tris) {
      b.expand(mesh.nodes[t[0]]); b.expand(mesh.nodes[t[1]]); b.expand(mesh.nodes[t[2]]);
    }
  }
  return b;
}

Result<FacetModel> build_remeshed_facet_model(const FacetModel& orig,
                                              const GmshMshData& msh,
                                              const FacetingSpec& spec,
                                              bool classified) {
  FacetModel out;
  out.faceting_tol = orig.faceting_tol;
  out.geometry_resabs = orig.geometry_resabs;

  std::unordered_map<int, std::size_t> msh_surf_by_tag;
  for (std::size_t mi = 0; mi < msh.surfaces.size(); ++mi) {
    msh_surf_by_tag[msh.surfaces[mi].tag] = mi;
  }
  bool exact_tags = !classified && msh.surfaces.size() == orig.surfaces.size();
  if (exact_tags) {
    for (std::size_t si = 0; si < orig.surfaces.size(); ++si) {
      if (msh_surf_by_tag.count(static_cast<int>(si + 1)) == 0) { exact_tags = false; break; }
    }
  }

  if (exact_tags) {
    out.volumes = orig.volumes;
    out.surfaces = orig.surfaces;
    for (std::size_t si = 0; si < out.surfaces.size(); ++si) {
      out.surfaces[si].tris = msh.surfaces[msh_surf_by_tag[static_cast<int>(si + 1)]].tris;
    }
    std::unordered_map<int, std::size_t> msh_vol_by_tag;
    for (std::size_t mv = 0; mv < msh.volumes.size(); ++mv) {
      msh_vol_by_tag[msh.volumes[mv].tag] = mv;
    }
    for (std::size_t vi = 0; vi < out.volumes.size(); ++vi) {
      out.volumes[vi].tets.clear();
      if (auto it = msh_vol_by_tag.find(static_cast<int>(vi + 1)); it != msh_vol_by_tag.end()) {
        out.volumes[vi].tets = msh.volumes[it->second].tets;
      }
    }
  } else {
    out.volumes.resize(orig.volumes.size());
    for (std::size_t vi = 0; vi < orig.volumes.size(); ++vi) {
      out.volumes[vi].global_id = orig.volumes[vi].global_id;
      out.volumes[vi].name = orig.volumes[vi].name;
      out.volumes[vi].material = orig.volumes[vi].material;
    }
    out.surfaces.resize(msh.surfaces.size());
    for (std::size_t si = 0; si < msh.surfaces.size(); ++si) {
      out.surfaces[si].global_id = static_cast<std::uint32_t>(si + 1);
      out.surfaces[si].tris = msh.surfaces[si].tris;
    }
    const double diag = std::max(1e-6, facet_model_bbox(orig).diagonal());
    std::vector<bool> mv_used(msh.volumes.size(), false);
    for (std::size_t vi = 0; vi < orig.volumes.size() && !msh.volumes.empty(); ++vi) {
      const BBox ob = volume_bbox_of(orig, vi);
      std::size_t best_mv = std::numeric_limits<std::size_t>::max();
      double best_score = std::numeric_limits<double>::infinity();
      for (std::size_t mv = 0; mv < msh.volumes.size(); ++mv) {
        if (mv_used[mv]) continue;
        const double score = detail::bbox_max_corner_diff(ob, msh.volumes[mv].bbox) / diag;
        if (score < best_score) { best_score = score; best_mv = mv; }
      }
      if (best_mv != std::numeric_limits<std::size_t>::max()) {
        mv_used[best_mv] = true;
        out.volumes[vi].tets = msh.volumes[best_mv].tets;
        for (int stag : msh.volumes[best_mv].surface_tags) {
          const int ast = std::abs(stag);
          auto it = msh_surf_by_tag.find(ast);
          if (it == msh_surf_by_tag.end()) continue;
          const std::uint32_t si = static_cast<std::uint32_t>(it->second);
          out.volumes[vi].surf_indices.push_back(si);
          if (stag < 0) out.surfaces[si].rev_vol = static_cast<std::int32_t>(vi);
          else if (out.surfaces[si].fwd_vol < 0) out.surfaces[si].fwd_vol = static_cast<std::int32_t>(vi);
          else out.surfaces[si].rev_vol = static_cast<std::int32_t>(vi);
        }
      }
    }
  }

  out.nodes = detail::compact_referenced_nodes(msh.nodes, out.surfaces, out.volumes);
  orient_volumes_outward(out);
  std::size_t total_tris = 0;
  for (const auto& s : out.surfaces) total_tris += s.tris.size();
  if (total_tris == 0) {
    return Result<FacetModel>::err(ErrorCode::FacetingError,
                                   "Gmsh discrete remesh produced no surface triangles");
  }
  if (spec.generate_volume_tets && total_tetrahedra(out) == 0) {
    return Result<FacetModel>::err(ErrorCode::FacetingError,
                                   "Gmsh discrete remesh produced no 3D tetrahedra");
  }
  return Result<FacetModel>::ok(std::move(out));
}

}  // namespace

Status write_facet_model_msh(
    const FacetModel& mesh,
    std::string_view filepath,
    bool include_tets,
    const std::vector<std::pair<int, std::string>>& extra_phys_surfs,
    const std::unordered_map<std::size_t, int>& surf_phys_tag) {
  if (mesh.nodes.empty() || mesh.surfaces.empty()) {
    return Status::err(ErrorCode::InvalidArgument, "FacetModel has no mesh to export");
  }
  std::ofstream out{std::string(filepath)};
  if (!out) return Status::err(ErrorCode::IoError, "Cannot create Gmsh .msh file");
  out << std::setprecision(12);
  out << "$MeshFormat\n4.1 0 8\n$EndMeshFormat\n";

  out << "$PhysicalNames\n" << (extra_phys_surfs.size() + mesh.volumes.size()) << "\n";
  for (const auto& [tag, nm] : extra_phys_surfs) out << "2 " << tag << " \"" << nm << "\"\n";
  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    const auto& v = mesh.volumes[vi];
    const std::string label = !v.material.empty() ? v.material
                                                  : (v.name.empty() ? ("vol_" + std::to_string(v.global_id)) : v.name);
    out << "3 " << (vi + 1) << " \"" << label << "\"\n";
  }
  out << "$EndPhysicalNames\n";

  out << "$Entities\n0 0 " << mesh.surfaces.size() << " " << mesh.volumes.size() << "\n";
  std::vector<BBox> sbboxes(mesh.surfaces.size());
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    for (const auto& t : mesh.surfaces[si].tris) {
      sbboxes[si].expand(mesh.nodes[t[0]]); sbboxes[si].expand(mesh.nodes[t[1]]); sbboxes[si].expand(mesh.nodes[t[2]]);
    }
    const BBox& b = sbboxes[si];
    out << (si + 1) << " " << b.lo.x << " " << b.lo.y << " " << b.lo.z << " "
        << b.hi.x << " " << b.hi.y << " " << b.hi.z;
    if (auto it = surf_phys_tag.find(si); it != surf_phys_tag.end()) out << " 1 " << it->second << " 0\n";
    else out << " 0 0\n";
  }
  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    const auto& v = mesh.volumes[vi];
    BBox vb;
    for (std::uint32_t si : v.surf_indices) vb.expand_box(sbboxes[si]);
    out << (vi + 1) << " " << vb.lo.x << " " << vb.lo.y << " " << vb.lo.z << " "
        << vb.hi.x << " " << vb.hi.y << " " << vb.hi.z << " 1 " << (vi + 1) << " " << v.surf_indices.size();
    for (std::uint32_t si : v.surf_indices) {
      const int sign = (mesh.surfaces[si].rev_vol == static_cast<std::int32_t>(vi)) ? -1 : 1;
      out << " " << (sign * static_cast<int>(si + 1));
    }
    out << "\n";
  }
  out << "$EndEntities\n";

  const std::size_t nn = mesh.nodes.size();
  out << "$Nodes\n1 " << nn << " 1 " << nn << "\n3 1 0 " << nn << "\n";
  for (std::size_t i = 1; i <= nn; ++i) out << i << "\n";
  for (const Vec3& p : mesh.nodes) out << p.x << " " << p.y << " " << p.z << "\n";
  out << "$EndNodes\n";

  std::size_t nblocks = 0, nelems = 0;
  for (const auto& s : mesh.surfaces) if (!s.tris.empty()) { ++nblocks; nelems += s.tris.size(); }
  if (include_tets) for (const auto& v : mesh.volumes) if (!v.tets.empty()) { ++nblocks; nelems += v.tets.size(); }
  out << "$Elements\n" << nblocks << " " << nelems << " 1 " << std::max<std::size_t>(1, nelems) << "\n";
  std::size_t eid = 1;
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    const auto& s = mesh.surfaces[si];
    if (s.tris.empty()) continue;
    out << "2 " << (si + 1) << " 2 " << s.tris.size() << "\n";
    for (const auto& t : s.tris) out << eid++ << " " << (t[0] + 1) << " " << (t[1] + 1) << " " << (t[2] + 1) << "\n";
  }
  if (include_tets) {
    for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
      const auto& v = mesh.volumes[vi];
      if (v.tets.empty()) continue;
      out << "3 " << (vi + 1) << " 4 " << v.tets.size() << "\n";
      for (const auto& tet : v.tets) out << eid++ << " " << (tet[0] + 1) << " " << (tet[1] + 1) << " " << (tet[2] + 1) << " " << (tet[3] + 1) << "\n";
    }
  }
  out << "$EndElements\n";
  return Status::ok();
}

Result<FacetModel> remesh_facet_model_gmsh(const FacetModel& in_mesh, const FacetingSpec& spec) {
  const std::string gmsh_bin = find_gmsh_executable();
  if (gmsh_bin.empty()) {
    return Result<FacetModel>::err(ErrorCode::FacetingError,
                                   "Gmsh executable not found on PATH or /usr/bin/gmsh. Install 'gmsh' to remesh .h5m/discrete models.");
  }
  if (in_mesh.nodes.empty() || in_mesh.surfaces.empty()) {
    return Result<FacetModel>::err(ErrorCode::InvalidArgument, "Cannot remesh an empty FacetModel");
  }
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  RemeshTempGuard tmp{std::filesystem::temp_directory_path() / ("cad2dagmc_remesh_" + std::to_string(::getpid()) + "_" + std::to_string(stamp))};
  std::error_code ec;
  std::filesystem::create_directories(tmp.dir, ec);
  if (ec) return Result<FacetModel>::err(ErrorCode::IoError, "Failed to create Gmsh remesh temp directory");

  const std::filesystem::path in_msh = tmp.dir / "in.msh";
  const std::filesystem::path geo_path = tmp.dir / "remesh.geo";
  const std::filesystem::path out_msh = tmp.dir / "out.msh";
  if (Status wst = write_facet_model_msh(in_mesh, in_msh.string(), false); wst.is_err()) {
    return Result<FacetModel>::err(wst.error().code, wst.error().message);
  }

  const BBox model_bbox = facet_model_bbox(in_mesh);
  std::vector<std::pair<BBox, FacetingOverride>> overrides;
  for (const auto& [vid, ov] : spec.per_volume) {
    for (std::size_t vi = 0; vi < in_mesh.volumes.size(); ++vi) {
      if (in_mesh.volumes[vi].global_id == vid.value) overrides.emplace_back(volume_bbox_of(in_mesh, vi), ov);
    }
  }
  for (const auto& [sid, ov] : spec.per_surface) {
    for (const auto& s : in_mesh.surfaces) {
      if (s.global_id == sid.value) {
        BBox sb;
        for (const auto& t : s.tris) { sb.expand(in_mesh.nodes[t[0]]); sb.expand(in_mesh.nodes[t[1]]); sb.expand(in_mesh.nodes[t[2]]); }
        overrides.emplace_back(sb, ov);
      }
    }
  }

  auto write_geo = [&](bool classify, bool safe_fallback) -> Status {
    std::ofstream geo_out(geo_path);
    if (!geo_out) return Status::err(ErrorCode::IoError, "Failed to write Gmsh remesh .geo");
    const int nthreads = safe_fallback ? 1 : detail::resolve_gmsh_threads(spec);
    std::ostringstream out;
    out << std::setprecision(12)
        << "General.NumThreads = " << nthreads << ";\nMesh.MaxNumThreads1D = 1;\nMesh.MaxNumThreads2D = 1;\n"
        << "Mesh.MaxNumThreads3D = " << nthreads << ";\nMerge \"in.msh\";\nCreateTopology;\n";
    if (classify) out << "ClassifySurfaces{40 * Pi / 180, 1, 0, 180 * Pi / 180};\n";
    out << "CreateGeometry;\n";
    detail::append_gmsh_sizing_and_solve(out, model_bbox, spec, overrides, safe_fallback, false, "out.msh");
    geo_out << out.str();
    return Status::ok();
  };

  bool classified = false;
  if (Status wst = write_geo(false, false); wst.is_err()) return Result<FacetModel>::err(wst.error().code, wst.error().message);
  std::string gmsh_log;
  Status rst = detail::run_gmsh_process(gmsh_bin, tmp.dir, geo_path, detail::resolve_gmsh_threads(spec), spec.cancel, gmsh_log);
  if (rst.is_err() && rst.error().code != ErrorCode::Cancelled) {
    std::filesystem::remove(out_msh, ec);
    classified = true;
    if (Status wst = write_geo(true, true); wst.is_err()) return Result<FacetModel>::err(wst.error().code, wst.error().message);
    std::string fb_log;
    Status fb_rst = detail::run_gmsh_process(gmsh_bin, tmp.dir, geo_path, 1, spec.cancel, fb_log);
    if (fb_rst.is_err()) return Result<FacetModel>::err(fb_rst.error().code, fb_rst.error().message);
  } else if (rst.is_err()) {
    return Result<FacetModel>::err(rst.error().code, rst.error().message);
  }

  auto parsed = parse_gmsh_msh4(out_msh.string());
  if (parsed.is_err()) return Result<FacetModel>::err(parsed.error().code, parsed.error().message);
  return build_remeshed_facet_model(in_mesh, parsed.value(), spec, classified);
}

}  // namespace cad2dagmc
