// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/dagmc/companion_io.hpp"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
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

  // Assign an integer material_id to each unique material name.
  std::unordered_map<std::string, int> mat_to_id;
  int next_mat = 1;
  for (const auto& v : mesh.volumes) {
    if (!mat_to_id.count(v.material)) {
      mat_to_id[v.material] = next_mat++;
    }
  }

  std::size_t total_tris = 0;
  for (const auto& s : mesh.surfaces) {
    total_tris += s.tris.size();
  }

  out << "# vtk DataFile Version 3.0\n";
  out << "cad2dagmc surface mesh\n";
  out << "ASCII\n";
  out << "DATASET POLYDATA\n";
  out << "POINTS " << mesh.nodes.size() << " double\n";
  out << std::setprecision(12);
  for (const Vec3& p : mesh.nodes) {
    out << p.x << " " << p.y << " " << p.z << "\n";
  }

  out << "POLYGONS " << total_tris << " " << (total_tris * 4) << "\n";
  std::vector<int> cell_surf;
  std::vector<int> cell_vol;
  std::vector<int> cell_mat;
  cell_surf.reserve(total_tris);
  cell_vol.reserve(total_tris);
  cell_mat.reserve(total_tris);

  for (const auto& s : mesh.surfaces) {
    const int vid = (s.fwd_vol >= 0)
                        ? static_cast<int>(mesh.volumes[s.fwd_vol].global_id)
                        : 0;
    const int mid = (s.fwd_vol >= 0)
                        ? mat_to_id[mesh.volumes[s.fwd_vol].material]
                        : 0;
    for (const auto& t : s.tris) {
      out << "3 " << t[0] << " " << t[1] << " " << t[2] << "\n";
      cell_surf.push_back(static_cast<int>(s.global_id));
      cell_vol.push_back(vid);
      cell_mat.push_back(mid);
    }
  }

  out << "CELL_DATA " << total_tris << "\n";
  out << "SCALARS surface_id int 1\nLOOKUP_TABLE default\n";
  for (int v : cell_surf) out << v << "\n";
  out << "SCALARS volume_id int 1\nLOOKUP_TABLE default\n";
  for (int v : cell_vol) out << v << "\n";
  out << "SCALARS material_id int 1\nLOOKUP_TABLE default\n";
  for (int v : cell_mat) out << v << "\n";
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
