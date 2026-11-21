// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/dagmc/companion_io.hpp"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

#include "cad2dagmc/core/predicates.hpp"

namespace cad2dagmc {

Status write_vtk(const DagmcModel& model, std::string_view filepath) {
  const FacetModel& mesh = model.mesh;
  std::ofstream out{std::string(filepath)};
  if (!out) {
    return Status::err(ErrorCode::IoError, "Cannot create VTK file");
  }

  std::unordered_map<std::string, int> mat_to_id;
  int next_mat = 1;
  for (const auto& v : mesh.volumes) {
    if (!mat_to_id.count(v.material)) mat_to_id[v.material] = next_mat++;
  }

  std::size_t total_tris = 0;
  for (const auto& s : mesh.surfaces) total_tris += s.tris.size();
  const std::size_t total_tets = total_tetrahedra(mesh);
  const bool has_tets = (total_tets > 0);
  const std::size_t total_cells = total_tris + total_tets;

  out << "# vtk DataFile Version 3.0\n";
  out << (has_tets ? "cad2dagmc conformal surface + volume mesh\n"
                   : "cad2dagmc surface mesh\n");
  out << "ASCII\n";
  out << (has_tets ? "DATASET UNSTRUCTURED_GRID\n" : "DATASET POLYDATA\n");
  out << "POINTS " << mesh.nodes.size() << " double\n";
  out << std::setprecision(12);
  for (const Vec3& p : mesh.nodes) out << p.x << " " << p.y << " " << p.z << "\n";

  const std::size_t cell_ints = (total_tris * 4) + (total_tets * 5);
  out << (has_tets ? "CELLS " : "POLYGONS ") << total_cells << " " << cell_ints << "\n";

  std::vector<int> cell_surf, cell_vol, cell_mat, cell_types;
  cell_surf.reserve(total_cells);
  cell_vol.reserve(total_cells);
  cell_mat.reserve(total_cells);
  if (has_tets) cell_types.reserve(total_cells);

  for (const auto& s : mesh.surfaces) {
    const int vid = (s.fwd_vol >= 0)
                        ? static_cast<int>(mesh.volumes[s.fwd_vol].global_id)
                        : 0;
    const int mid = (s.fwd_vol >= 0) ? mat_to_id[mesh.volumes[s.fwd_vol].material] : 0;
    for (const auto& t : s.tris) {
      out << "3 " << t[0] << " " << t[1] << " " << t[2] << "\n";
      cell_surf.push_back(static_cast<int>(s.global_id));
      cell_vol.push_back(vid);
      cell_mat.push_back(mid);
      if (has_tets) cell_types.push_back(5);  // VTK_TRIANGLE
    }
  }
  if (has_tets) {
    for (const auto& v : mesh.volumes) {
      const int vid = static_cast<int>(v.global_id);
      const int mid = mat_to_id[v.material];
      for (const auto& tet : v.tets) {
        out << "4 " << tet[0] << " " << tet[1] << " " << tet[2] << " " << tet[3] << "\n";
        cell_surf.push_back(0);
        cell_vol.push_back(vid);
        cell_mat.push_back(mid);
        cell_types.push_back(10);  // VTK_TETRA
      }
    }
    out << "CELL_TYPES " << total_cells << "\n";
    for (int ct : cell_types) out << ct << "\n";
  }

  out << "CELL_DATA " << total_cells << "\n";
  out << "SCALARS surface_id int 1\nLOOKUP_TABLE default\n";
  for (int v : cell_surf) out << v << "\n";
  out << "SCALARS volume_id int 1\nLOOKUP_TABLE default\n";
  for (int v : cell_vol) out << v << "\n";
  out << "SCALARS material_id int 1\nLOOKUP_TABLE default\n";
  for (int v : cell_mat) out << v << "\n";
  return Status::ok();
}

Status write_gmsh_msh(const DagmcModel& model, std::string_view filepath) {
  const FacetModel& mesh = model.mesh;
  if (mesh.nodes.empty() || mesh.surfaces.empty()) {
    return Status::err(ErrorCode::InvalidArgument, "DagmcModel has no mesh to export");
  }
  std::ofstream out{std::string(filepath)};
  if (!out) {
    return Status::err(ErrorCode::IoError, "Cannot create Gmsh .msh file");
  }
  out << std::setprecision(12);
  out << "$MeshFormat\n4.1 0 8\n$EndMeshFormat\n";

  // $PhysicalNames: boundary BCs (dim=2) + volume names/materials (dim=3)
  std::vector<std::pair<int, std::string>> phys_surfs;
  std::unordered_map<std::size_t, int> surf_phys_tag;
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    if (!mesh.surfaces[si].bc.empty()) {
      const int ptag = static_cast<int>(si + 1);
      surf_phys_tag[si] = ptag;
      phys_surfs.emplace_back(ptag, "boundary:" + mesh.surfaces[si].bc);
    }
  }
  const std::size_t total_phys = phys_surfs.size() + mesh.volumes.size();
  out << "$PhysicalNames\n" << total_phys << "\n";
  for (const auto& [tag, nm] : phys_surfs) out << "2 " << tag << " \"" << nm << "\"\n";
  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    const auto& v = mesh.volumes[vi];
    const std::string label = !v.material.empty()
                                  ? v.material
                                  : (v.name.empty() ? ("vol_" + std::to_string(v.global_id)) : v.name);
    out << "3 " << (vi + 1) << " \"" << label << "\"\n";
  }
  out << "$EndPhysicalNames\n";

  auto compute_surf_bbox = [&](const FacetSurface& s) -> BBox {
    BBox b;
    for (const auto& t : s.tris) { b.expand(mesh.nodes[t[0]]); b.expand(mesh.nodes[t[1]]); b.expand(mesh.nodes[t[2]]); }
    return b;
  };
  out << "$Entities\n0 0 " << mesh.surfaces.size() << " " << mesh.volumes.size() << "\n";
  std::vector<BBox> sbboxes(mesh.surfaces.size());
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    sbboxes[si] = compute_surf_bbox(mesh.surfaces[si]);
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
        << vb.hi.x << " " << vb.hi.y << " " << vb.hi.z << " 1 " << (vi + 1) << " "
        << v.surf_indices.size();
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
  for (const auto& s : mesh.surfaces) { if (!s.tris.empty()) { ++nblocks; nelems += s.tris.size(); } }
  for (const auto& v : mesh.volumes) { if (!v.tets.empty()) { ++nblocks; nelems += v.tets.size(); } }
  out << "$Elements\n" << nblocks << " " << nelems << " 1 " << std::max<std::size_t>(1, nelems) << "\n";
  std::size_t eid = 1;
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    const auto& s = mesh.surfaces[si];
    if (s.tris.empty()) continue;
    out << "2 " << (si + 1) << " 2 " << s.tris.size() << "\n";
    for (const auto& t : s.tris) out << eid++ << " " << (t[0] + 1) << " " << (t[1] + 1) << " " << (t[2] + 1) << "\n";
  }
  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    const auto& v = mesh.volumes[vi];
    if (v.tets.empty()) continue;
    out << "3 " << (vi + 1) << " 4 " << v.tets.size() << "\n";
    for (const auto& tet : v.tets) {
      out << eid++ << " " << (tet[0] + 1) << " " << (tet[1] + 1) << " "
          << (tet[2] + 1) << " " << (tet[3] + 1) << "\n";
    }
  }
  out << "$EndElements\n";
  return Status::ok();
}

Status write_volume_stl(const FacetModel& mesh,
                        std::uint32_t vol_idx,
                        std::string_view filepath) {
  if (vol_idx >= mesh.volumes.size()) {
    return Status::err(ErrorCode::InvalidArgument, "Invalid volume index");
  }
  std::ofstream out(std::string(filepath), std::ios::binary);
  if (!out) {
    return Status::err(ErrorCode::IoError, "Cannot create STL file");
  }

  std::uint32_t n_tris = 0;
  for (std::uint32_t si : mesh.volumes[vol_idx].surf_indices) {
    n_tris += static_cast<std::uint32_t>(mesh.surfaces[si].tris.size());
  }

  char header[80] = {};
  std::strncpy(header, "cad2dagmc binary STL", sizeof(header) - 1);
  out.write(header, 80);
  out.write(reinterpret_cast<const char*>(&n_tris), 4);

  for (std::uint32_t si : mesh.volumes[vol_idx].surf_indices) {
    const FacetSurface& s = mesh.surfaces[si];
    const bool rev = (s.rev_vol == static_cast<std::int32_t>(vol_idx));
    for (const auto& t : s.tris) {
      const Vec3& p0 = mesh.nodes[t[0]];
      const Vec3& p1 = mesh.nodes[rev ? t[2] : t[1]];
      const Vec3& p2 = mesh.nodes[rev ? t[1] : t[2]];
      const Vec3 n = triangle_normal(p0, p1, p2);
      const float rec[12] = {
          static_cast<float>(n.x),  static_cast<float>(n.y),  static_cast<float>(n.z),
          static_cast<float>(p0.x), static_cast<float>(p0.y), static_cast<float>(p0.z),
          static_cast<float>(p1.x), static_cast<float>(p1.y), static_cast<float>(p1.z),
          static_cast<float>(p2.x), static_cast<float>(p2.y), static_cast<float>(p2.z),
      };
      const std::uint16_t attr = 0;
      out.write(reinterpret_cast<const char*>(rec), 48);
      out.write(reinterpret_cast<const char*>(&attr), 2);
    }
  }
  return Status::ok();
}

}  // namespace cad2dagmc
