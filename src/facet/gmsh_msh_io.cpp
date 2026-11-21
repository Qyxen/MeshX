// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/facet/gmsh_facet.hpp"

#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>

namespace cad2dagmc {
namespace {

void skip_ints(std::istream& in, std::size_t count) {
  for (std::size_t k = 0; k < count; ++k) {
    int tmp = 0;
    in >> tmp;
  }
}

}  // namespace

Result<GmshMshData> parse_gmsh_msh4(std::string_view msh_path) {
  std::ifstream in{std::string(msh_path)};
  if (!in) {
    return Result<GmshMshData>::err(ErrorCode::IoError,
                                    "Cannot open Gmsh .msh file: " + std::string(msh_path));
  }

  GmshMshData data;
  std::unordered_map<std::uint64_t, std::uint32_t> node_map;
  std::unordered_map<int, std::size_t> surf_idx_by_tag;
  std::unordered_map<int, std::size_t> vol_idx_by_tag;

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
    } else if (line == "$PhysicalNames") {
      std::size_t nnames = 0;
      if (!(in >> nnames)) {
        return Result<GmshMshData>::err(ErrorCode::IoError, "Malformed $PhysicalNames header");
      }
      for (std::size_t i = 0; i < nnames; ++i) {
        int dim = 0, ptag = 0;
        std::string pname;
        in >> dim >> ptag;
        std::getline(in, pname);
        const std::size_t q0 = pname.find('"');
        const std::size_t q1 = pname.rfind('"');
        if (q0 != std::string::npos && q1 != std::string::npos && q1 > q0) {
          pname = pname.substr(q0 + 1, q1 - q0 - 1);
        } else {
          std::istringstream pss(pname);
          pss >> pname;
        }
        if (dim == 2) data.phys_names_2d[ptag] = pname;
        else if (dim == 3) data.phys_names_3d[ptag] = pname;
      }
    } else if (line == "$Entities") {
      std::size_t np = 0, nc = 0, ns = 0, nv = 0;
      if (!(in >> np >> nc >> ns >> nv)) {
        return Result<GmshMshData>::err(ErrorCode::IoError, "Malformed $Entities header");
      }
      for (std::size_t i = 0; i < np; ++i) {
        int tag = 0;
        double x = 0, y = 0, z = 0;
        std::size_t nphys = 0;
        in >> tag >> x >> y >> z >> nphys;
        skip_ints(in, nphys);
      }
      for (std::size_t i = 0; i < nc; ++i) {
        int tag = 0;
        double x0, y0, z0, x1, y1, z1;
        std::size_t nphys = 0, nb = 0;
        in >> tag >> x0 >> y0 >> z0 >> x1 >> y1 >> z1 >> nphys;
        skip_ints(in, nphys);
        in >> nb;
        skip_ints(in, nb);
      }
      for (std::size_t i = 0; i < ns; ++i) {
        GmshSurfaceEntity s;
        std::size_t nphys = 0, nb = 0;
        in >> s.tag >> s.bbox.lo.x >> s.bbox.lo.y >> s.bbox.lo.z
           >> s.bbox.hi.x >> s.bbox.hi.y >> s.bbox.hi.z >> nphys;
        for (std::size_t k = 0; k < nphys; ++k) {
          int pt = 0;
          in >> pt;
          if (k == 0) s.phys_tag = pt;
        }
        in >> nb;
        skip_ints(in, nb);
        surf_idx_by_tag[s.tag] = data.surfaces.size();
        data.surfaces.push_back(std::move(s));
      }
      for (std::size_t i = 0; i < nv; ++i) {
        GmshVolumeEntity v;
        std::size_t nphys = 0, nb = 0;
        in >> v.tag >> v.bbox.lo.x >> v.bbox.lo.y >> v.bbox.lo.z
           >> v.bbox.hi.x >> v.bbox.hi.y >> v.bbox.hi.z >> nphys;
        for (std::size_t k = 0; k < nphys; ++k) {
          int pt = 0;
          in >> pt;
          if (k == 0) v.phys_tag = pt;
        }
        in >> nb;
        v.surface_tags.resize(nb);
        for (std::size_t k = 0; k < nb; ++k) {
          in >> v.surface_tags[k];
          v.surface_tags[k] = std::abs(v.surface_tags[k]);
        }
        vol_idx_by_tag[v.tag] = data.volumes.size();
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
        std::getline(in, rest);
        for (std::size_t i = 0; i < n_in; ++i) {
          std::getline(in, rest);
          if (dim == 2 && etype == 2) {
            auto it = surf_idx_by_tag.find(tag);
            if (it == surf_idx_by_tag.end()) {
              surf_idx_by_tag[tag] = data.surfaces.size();
              data.surfaces.push_back(GmshSurfaceEntity{tag, 0, {}, {}});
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
          } else if (dim == 3 && etype == 4) {
            auto it = vol_idx_by_tag.find(tag);
            if (it == vol_idx_by_tag.end()) {
              vol_idx_by_tag[tag] = data.volumes.size();
              data.volumes.push_back(GmshVolumeEntity{tag, 0, {}, {}, {}});
              it = vol_idx_by_tag.find(tag);
            }
            std::istringstream ess(rest);
            std::uint64_t etag = 0, n0 = 0, n1 = 0, n2 = 0, n3 = 0;
            if (ess >> etag >> n0 >> n1 >> n2 >> n3) {
              const auto i0 = node_map.find(n0);
              const auto i1 = node_map.find(n1);
              const auto i2 = node_map.find(n2);
              const auto i3 = node_map.find(n3);
              if (i0 != node_map.end() && i1 != node_map.end() &&
                  i2 != node_map.end() && i3 != node_map.end()) {
                data.volumes[it->second].tets.push_back(
                    {i0->second, i1->second, i2->second, i3->second});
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

}  // namespace cad2dagmc
