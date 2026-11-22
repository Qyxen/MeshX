// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/facet/gmsh_facet.hpp"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <string>
#include <vector>

namespace cad2dagmc {
namespace {

template <typename T>
void write_pod(std::ostream& out, const T& v) {
  out.write(reinterpret_cast<const char*>(&v), sizeof(T));
}

}  // namespace

Status write_facet_model_msh(
    const FacetModel& mesh,
    std::string_view filepath,
    bool include_tets,
    const std::vector<std::pair<int, std::string>>& extra_phys_surfs,
    const std::unordered_map<std::size_t, int>& surf_phys_tag,
    bool binary) {
  if (mesh.nodes.empty() || mesh.surfaces.empty()) {
    return Status::err(ErrorCode::InvalidArgument, "FacetModel has no mesh to export");
  }
  std::ofstream out{std::string(filepath), binary ? std::ios::binary : std::ios::out};
  if (!out) return Status::err(ErrorCode::IoError, "Cannot create Gmsh .msh file");
  out << std::setprecision(12);
  out << "$MeshFormat\n4.1 " << (binary ? 1 : 0) << " " << sizeof(std::size_t) << "\n";
  if (binary) {
    const std::int32_t one = 1;
    write_pod(out, one);
    out << "\n";
  }
  out << "$EndMeshFormat\n";

  out << "$PhysicalNames\n" << (extra_phys_surfs.size() + mesh.volumes.size()) << "\n";
  for (const auto& [tag, nm] : extra_phys_surfs) out << "2 " << tag << " \"" << nm << "\"\n";
  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    const auto& v = mesh.volumes[vi];
    const std::string label = !v.material.empty() ? v.material
                                                  : (v.name.empty() ? ("vol_" + std::to_string(v.global_id)) : v.name);
    out << "3 " << (vi + 1) << " \"" << label << "\"\n";
  }
  out << "$EndPhysicalNames\n";

  std::vector<BBox> sbboxes(mesh.surfaces.size());
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    for (const auto& t : mesh.surfaces[si].tris) {
      sbboxes[si].expand(mesh.nodes[t[0]]); sbboxes[si].expand(mesh.nodes[t[1]]); sbboxes[si].expand(mesh.nodes[t[2]]);
    }
  }
  out << "$Entities\n";
  if (binary) {
    const std::size_t hdr[4] = {0, 0, mesh.surfaces.size(), mesh.volumes.size()};
    out.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));
    for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
      const int tag = static_cast<int>(si + 1);
      const BBox& b = sbboxes[si];
      const double bb[6] = {b.lo.x, b.lo.y, b.lo.z, b.hi.x, b.hi.y, b.hi.z};
      write_pod(out, tag); out.write(reinterpret_cast<const char*>(bb), sizeof(bb));
      auto it = surf_phys_tag.find(si);
      const std::size_t nphys = (it != surf_phys_tag.end()) ? 1 : 0, nb = 0;
      write_pod(out, nphys);
      if (nphys > 0) write_pod(out, it->second);
      write_pod(out, nb);
    }
    for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
      const auto& v = mesh.volumes[vi];
      BBox vb;
      for (std::uint32_t si : v.surf_indices) vb.expand_box(sbboxes[si]);
      const int tag = static_cast<int>(vi + 1), ptag = tag;
      const double bb[6] = {vb.lo.x, vb.lo.y, vb.lo.z, vb.hi.x, vb.hi.y, vb.hi.z};
      const std::size_t nphys = 1, nb = v.surf_indices.size();
      write_pod(out, tag); out.write(reinterpret_cast<const char*>(bb), sizeof(bb));
      write_pod(out, nphys); write_pod(out, ptag); write_pod(out, nb);
      for (std::uint32_t si : v.surf_indices) {
        const int sgn = (mesh.surfaces[si].rev_vol == static_cast<std::int32_t>(vi)) ? -1 : 1;
        const int st = sgn * static_cast<int>(si + 1);
        write_pod(out, st);
      }
    }
    out << "\n$EndEntities\n";
  } else {
    out << "0 0 " << mesh.surfaces.size() << " " << mesh.volumes.size() << "\n";
    for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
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
  }

  const std::size_t nn = mesh.nodes.size();
  out << "$Nodes\n";
  if (binary) {
    const std::size_t nhdr[4] = {1, nn, 1, nn}, nb = nn;
    const int blk[3] = {3, 1, 0};
    out.write(reinterpret_cast<const char*>(nhdr), sizeof(nhdr));
    out.write(reinterpret_cast<const char*>(blk), sizeof(blk));
    write_pod(out, nb);
    std::vector<std::size_t> tags(nn);
    for (std::size_t i = 0; i < nn; ++i) tags[i] = i + 1;
    out.write(reinterpret_cast<const char*>(tags.data()), static_cast<std::streamsize>(tags.size() * sizeof(std::size_t)));
    out.write(reinterpret_cast<const char*>(mesh.nodes.data()), static_cast<std::streamsize>(nn * 3 * sizeof(double)));
    out << "\n$EndNodes\n";
  } else {
    out << "1 " << nn << " 1 " << nn << "\n3 1 0 " << nn << "\n";
    for (std::size_t i = 1; i <= nn; ++i) out << i << "\n";
    for (const Vec3& p : mesh.nodes) out << p.x << " " << p.y << " " << p.z << "\n";
    out << "$EndNodes\n";
  }

  std::size_t nblocks = 0, nelems = 0;
  for (const auto& s : mesh.surfaces) if (!s.tris.empty()) { ++nblocks; nelems += s.tris.size(); }
  if (include_tets) for (const auto& v : mesh.volumes) if (!v.tets.empty()) { ++nblocks; nelems += v.tets.size(); }
  out << "$Elements\n";
  std::size_t eid = 1;
  if (binary) {
    const std::size_t ehdr[4] = {nblocks, nelems, 1, std::max<std::size_t>(1, nelems)};
    out.write(reinterpret_cast<const char*>(ehdr), sizeof(ehdr));
    std::vector<std::size_t> ebuf;
    for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
      const auto& s = mesh.surfaces[si];
      if (s.tris.empty()) continue;
      const int blk[3] = {2, static_cast<int>(si + 1), 2};
      const std::size_t n_in = s.tris.size();
      out.write(reinterpret_cast<const char*>(blk), sizeof(blk)); write_pod(out, n_in);
      ebuf.resize(n_in * 4);
      for (std::size_t i = 0; i < n_in; ++i) {
        ebuf[i * 4 + 0] = eid++; ebuf[i * 4 + 1] = s.tris[i][0] + 1;
        ebuf[i * 4 + 2] = s.tris[i][1] + 1; ebuf[i * 4 + 3] = s.tris[i][2] + 1;
      }
      out.write(reinterpret_cast<const char*>(ebuf.data()), static_cast<std::streamsize>(ebuf.size() * sizeof(std::size_t)));
    }
    if (include_tets) {
      for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
        const auto& v = mesh.volumes[vi];
        if (v.tets.empty()) continue;
        const int blk[3] = {3, static_cast<int>(vi + 1), 4};
        const std::size_t n_in = v.tets.size();
        out.write(reinterpret_cast<const char*>(blk), sizeof(blk)); write_pod(out, n_in);
        ebuf.resize(n_in * 5);
        for (std::size_t i = 0; i < n_in; ++i) {
          ebuf[i * 5 + 0] = eid++; ebuf[i * 5 + 1] = v.tets[i][0] + 1;
          ebuf[i * 5 + 2] = v.tets[i][1] + 1; ebuf[i * 5 + 3] = v.tets[i][2] + 1;
          ebuf[i * 5 + 4] = v.tets[i][3] + 1;
        }
        out.write(reinterpret_cast<const char*>(ebuf.data()), static_cast<std::streamsize>(ebuf.size() * sizeof(std::size_t)));
      }
    }
    out << "\n$EndElements\n";
  } else {
    out << nblocks << " " << nelems << " 1 " << std::max<std::size_t>(1, nelems) << "\n";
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
  }
  return Status::ok();
}

}  // namespace cad2dagmc
