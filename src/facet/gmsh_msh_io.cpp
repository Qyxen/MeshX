// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/facet/gmsh_facet.hpp"

#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cmath>
#include <filesystem>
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

std::string strip_quotes(std::string s) {
  const std::size_t q0 = s.find('"');
  const std::size_t q1 = s.rfind('"');
  if (q0 != std::string::npos && q1 != std::string::npos && q1 > q0) {
    return s.substr(q0 + 1, q1 - q0 - 1);
  }
  std::istringstream pss(s);
  pss >> s;
  return s;
}

Result<std::filesystem::path> convert_msh_via_gmsh_to_ascii_v4(const std::filesystem::path& src) {
  const std::string gmsh_bin = find_gmsh_executable();
  if (gmsh_bin.empty()) {
    return Result<std::filesystem::path>::err(
        ErrorCode::UnsupportedFormat,
        "Binary or legacy Gmsh .msh requires 'gmsh' installed to convert to ASCII v4.1");
  }
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const std::filesystem::path dst =
      std::filesystem::temp_directory_path() /
      ("cad2dagmc_conv_" + std::to_string(::getpid()) + "_" + std::to_string(stamp) + ".msh");
  const pid_t pid = ::fork();
  if (pid < 0) return Result<std::filesystem::path>::err(ErrorCode::IoError, "Fork failed for gmsh .msh conversion");
  if (pid == 0) {
    std::string in_s = src.string();
    std::string out_s = dst.string();
    char* const argv[] = {
        const_cast<char*>(gmsh_bin.c_str()), const_cast<char*>(in_s.c_str()),
        const_cast<char*>("-save"),         const_cast<char*>("-format"),
        const_cast<char*>("msh4"),          const_cast<char*>("-string"),
        const_cast<char*>("Mesh.Binary=0;"),const_cast<char*>("-o"),
        const_cast<char*>(out_s.c_str()),   const_cast<char*>("-v"),
        const_cast<char*>("1"),             nullptr};
    ::execvp(gmsh_bin.c_str(), argv);
    _exit(127);
  }
  int status = 0;
  ::waitpid(pid, &status, 0);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || !std::filesystem::exists(dst)) {
    std::error_code ec;
    std::filesystem::remove(dst, ec);
    return Result<std::filesystem::path>::err(ErrorCode::IoError, "Failed to convert binary .msh via gmsh");
  }
  return Result<std::filesystem::path>::ok(dst);
}

Result<GmshMshData> parse_gmsh_msh2_stream(std::ifstream& in) {
  GmshMshData data;
  std::unordered_map<std::uint64_t, std::uint32_t> node_map;
  std::unordered_map<int, std::size_t> surf_idx_by_tag, vol_idx_by_tag;
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    if (line.back() == '\r') line.pop_back();
    if (line == "$PhysicalNames") {
      std::size_t n = 0; in >> n;
      for (std::size_t i = 0; i < n; ++i) {
        int d = 0, pt = 0; std::string nm; in >> d >> pt; std::getline(in, nm);
        nm = strip_quotes(nm);
        if (d == 2) data.phys_names_2d[pt] = nm;
        else if (d == 3) data.phys_names_3d[pt] = nm;
      }
    } else if (line == "$Nodes") {
      std::size_t n = 0; in >> n; data.nodes.reserve(n);
      for (std::size_t i = 0; i < n; ++i) {
        std::uint64_t id = 0; Vec3 pt{}; in >> id >> pt.x >> pt.y >> pt.z;
        node_map[id] = static_cast<std::uint32_t>(data.nodes.size());
        data.nodes.push_back(pt);
      }
    } else if (line == "$Elements") {
      std::size_t n = 0; in >> n; std::getline(in, line);
      for (std::size_t i = 0; i < n; ++i) {
        std::getline(in, line);
        std::istringstream ess(line);
        std::uint64_t eid = 0; int etype = 0, ntags = 0;
        if (!(ess >> eid >> etype >> ntags)) continue;
        int phys = 0, ent = 0;
        for (int t = 0; t < ntags; ++t) {
          int tv = 0; ess >> tv;
          if (t == 0) phys = tv; else if (t == 1) ent = tv;
        }
        if (etype == 2) {
          std::uint64_t n0 = 0, n1 = 0, n2 = 0;
          if (ess >> n0 >> n1 >> n2) {
            const int stag = (ent != 0) ? ent : (phys != 0 ? phys : 1);
            auto [it, ins] = surf_idx_by_tag.emplace(stag, data.surfaces.size());
            if (ins) data.surfaces.push_back(GmshSurfaceEntity{stag, phys, {}, {}});
            auto i0 = node_map.find(n0), i1 = node_map.find(n1), i2 = node_map.find(n2);
            if (i0 != node_map.end() && i1 != node_map.end() && i2 != node_map.end()) {
              data.surfaces[it->second].tris.push_back({i0->second, i1->second, i2->second});
            }
          }
        } else if (etype == 4) {
          std::uint64_t n0 = 0, n1 = 0, n2 = 0, n3 = 0;
          if (ess >> n0 >> n1 >> n2 >> n3) {
            const int vtag = (ent != 0) ? ent : (phys != 0 ? phys : 1);
            auto [it, ins] = vol_idx_by_tag.emplace(vtag, data.volumes.size());
            if (ins) data.volumes.push_back(GmshVolumeEntity{vtag, phys, {}, {}, {}});
            auto i0 = node_map.find(n0), i1 = node_map.find(n1), i2 = node_map.find(n2), i3 = node_map.find(n3);
            if (i0 != node_map.end() && i1 != node_map.end() && i2 != node_map.end() && i3 != node_map.end()) {
              data.volumes[it->second].tets.push_back({i0->second, i1->second, i2->second, i3->second});
            }
          }
        }
      }
    }
  }
  bool has_elems = false;
  for (const auto& s : data.surfaces) if (!s.tris.empty()) has_elems = true;
  for (const auto& v : data.volumes) if (!v.tets.empty()) has_elems = true;
  if (data.nodes.empty() || !has_elems) {
    return Result<GmshMshData>::err(ErrorCode::FacetingError, "Gmsh v2 .msh contains no triangles or tets");
  }
  return Result<GmshMshData>::ok(std::move(data));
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
      if (!(in >> ver >> ftype >> dsize)) {
        return Result<GmshMshData>::err(ErrorCode::UnsupportedFormat, "Malformed Gmsh $MeshFormat");
      }
      if (ftype == 0 && ver >= 2.0 && ver < 4.0) {
        std::getline(in, line);
        return parse_gmsh_msh2_stream(in);
      }
      if (ftype != 0 || ver < 4.0) {
        in.close();
        auto conv = convert_msh_via_gmsh_to_ascii_v4(std::filesystem::path(msh_path));
        if (conv.is_err()) return Result<GmshMshData>::err(conv.error().code, conv.error().message);
        auto res = parse_gmsh_msh4(conv.value().string());
        std::error_code ec;
        std::filesystem::remove(conv.value(), ec);
        return res;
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
        pname = strip_quotes(pname);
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

  bool has_tris_or_tets = false;
  for (const auto& s : data.surfaces) if (!s.tris.empty()) has_tris_or_tets = true;
  for (const auto& v : data.volumes) if (!v.tets.empty()) has_tris_or_tets = true;
  if (data.nodes.empty() || !has_tris_or_tets) {
    return Result<GmshMshData>::err(ErrorCode::FacetingError,
                                    "Gmsh .msh contains no surface triangles or tetrahedra");
  }
  return Result<GmshMshData>::ok(std::move(data));
}

}  // namespace cad2dagmc
