// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/verify/verify.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#include "cad2dagmc/core/bvh.hpp"
#include "cad2dagmc/core/predicates.hpp"

namespace cad2dagmc::verify {
namespace {

constexpr double kPi = 3.14159265358979323846;

std::uint64_t dir_edge_key(std::uint32_t a, std::uint32_t b) {
  return (static_cast<std::uint64_t>(a) << 32) | b;
}

std::uint64_t undir_edge_key(std::uint32_t a, std::uint32_t b) {
  if (a > b) std::swap(a, b);
  return (static_cast<std::uint64_t>(a) << 32) | b;
}

struct TriRef {
  std::uint32_t a, b, c;
};

struct VolumeBvh {
  BBox bbox;
  std::vector<TriRef> tris;
  Bvh bvh;
};

VolumeBvh build_volume_bvh(const FacetModel& mesh, std::uint32_t vi) {
  VolumeBvh vb;
  std::vector<BBox> tboxes;
  for (std::uint32_t si : mesh.volumes[vi].surf_indices) {
    const FacetSurface& s = mesh.surfaces[si];
    for (const auto& t : s.tris) {
      BBox tb;
      tb.expand(mesh.nodes[t[0]]);
      tb.expand(mesh.nodes[t[1]]);
      tb.expand(mesh.nodes[t[2]]);
      vb.bbox.expand_box(tb);
      tboxes.push_back(tb);
      vb.tris.push_back(TriRef{t[0], t[1], t[2]});
    }
  }
  vb.bvh.build(tboxes);
  return vb;
}

// Count ray crossings against one volume's triangulated boundary.
std::size_t count_ray_crossings(const FacetModel& mesh,
                                const VolumeBvh& vb,
                                const Ray& ray,
                                std::vector<std::uint32_t>& scratch) {
  scratch.clear();
  vb.bvh.query_ray(ray, 1e-12, 1e30, scratch);
  std::size_t hits = 0;
  for (std::uint32_t ti : scratch) {
    const TriRef& t = vb.tris[ti];
    if (ray_triangle_intersect(ray, mesh.nodes[t.a], mesh.nodes[t.b],
                               mesh.nodes[t.c], 1e-12)
            .has_value()) {
      ++hits;
    }
  }
  return hits;
}

Vec3 random_unit_dir(std::mt19937_64& rng) {
  std::uniform_real_distribution<double> u01(0.0, 1.0);
  const double z = 2.0 * u01(rng) - 1.0;
  const double phi = 2.0 * kPi * u01(rng);
  const double r = std::sqrt(std::max(0.0, 1.0 - z * z));
  return {r * std::cos(phi), r * std::sin(phi), z};
}

std::string json_escape(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (char c : s) {
    if (c == '"' || c == '\\') out.push_back('\\');
    out.push_back(c);
  }
  return out;
}

const char* severity_name(Severity s) {
  switch (s) {
    case Severity::Info:    return "info";
    case Severity::Warning: return "warning";
    case Severity::Error:   return "error";
  }
  return "error";
}

}  // namespace

VerifyReport verify_dagmc_model(const DagmcModel& model,
                                const VerifyOptions& opts) {
  const FacetModel& mesh = model.mesh;
  VerifyReport rep;
  rep.total_volumes = mesh.volumes.size();
  rep.total_surfaces = mesh.surfaces.size();
  rep.volumes.resize(mesh.volumes.size());

  // 1. Topology audit: unreferenced nodes, duplicate triangles, empty groups
  std::vector<bool> node_used(mesh.nodes.size(), false);
  for (const FacetSurface& s : mesh.surfaces) {
    rep.total_triangles += s.tris.size();
    std::unordered_set<std::string> seen_tris;
    for (const auto& t : s.tris) {
      for (std::uint32_t nid : t) {
        if (nid < node_used.size()) node_used[nid] = true;
      }
      std::array<std::uint32_t, 3> sorted_t = t;
      std::sort(sorted_t.begin(), sorted_t.end());
      std::string key = std::to_string(sorted_t[0]) + ":" +
                        std::to_string(sorted_t[1]) + ":" +
                        std::to_string(sorted_t[2]);
      if (!seen_tris.insert(key).second) {
        ++rep.duplicate_triangles;
      }
    }
  }
  for (const FacetVolume& v : mesh.volumes) {
    for (const auto& tet : v.tets) {
      for (std::uint32_t nid : tet) {
        if (nid < node_used.size()) node_used[nid] = true;
      }
    }
  }
  for (bool u : node_used) {
    if (!u) ++rep.unreferenced_nodes;
  }
  if (rep.duplicate_triangles > 0) {
    rep.issues.push_back(VerifyIssue{
        Severity::Warning, "duplicate_triangles", 0, {},
        "Found " + std::to_string(rep.duplicate_triangles) + " duplicate triangle(s)",
        "Check source geometry or enable duplicate removal in healer"});
  }
  if (rep.unreferenced_nodes > 0) {
    rep.issues.push_back(VerifyIssue{
        Severity::Warning, "unreferenced_nodes", 0, {},
        "Found " + std::to_string(rep.unreferenced_nodes) + " unreferenced node(s)",
        "Compact unused nodes before export"});
  }
  for (const DagmcGroup& g : model.groups) {
    if (g.vol_indices.empty() && g.surf_indices.empty()) {
      rep.issues.push_back(VerifyIssue{
          Severity::Warning, "empty_group", g.global_id, {},
          "Group '" + g.name + "' has no members",
          "Remove empty group or assign volumes/surfaces"});
    }
  }

  // 2. Per-volume watertightness, non-manifold edges, orientation, and material check
  for (std::uint32_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    const FacetVolume& vol = mesh.volumes[vi];
    VolumeVerifyRow& row = rep.volumes[vi];
    row.global_id = vol.global_id;
    row.name = vol.name;
    row.material = vol.material;
    row.signed_volume = volume_signed_volume(mesh, vi);

    if (opts.require_materials && vol.material.empty()) {
      rep.issues.push_back(VerifyIssue{
          Severity::Error, "missing_material", vol.global_id, {},
          "Volume " + std::to_string(vol.global_id) + " ('" + vol.name +
              "') has no material assigned",
          "Assign a material or mark as vacuum/void"});
    }
    if (row.signed_volume <= 0.0) {
      rep.issues.push_back(VerifyIssue{
          Severity::Error, "inverted_volume", vol.global_id, {},
          "Volume " + std::to_string(vol.global_id) +
              " has non-positive signed volume (" +
              std::to_string(row.signed_volume) + ")",
          "Run orient_volumes_outward() or check surface senses"});
    }

    std::unordered_map<std::uint64_t, std::int32_t> directed;
    std::unordered_map<std::uint64_t, std::int32_t> undirected;
    std::unordered_map<std::uint64_t, std::uint32_t> edge_surf;
    for (std::uint32_t si : vol.surf_indices) {
      const FacetSurface& s = mesh.surfaces[si];
      const bool rev = (s.rev_vol == static_cast<std::int32_t>(vi));
      for (const auto& t : s.tris) {
        const std::uint32_t a = t[0];
        const std::uint32_t b = rev ? t[2] : t[1];
        const std::uint32_t c = rev ? t[1] : t[2];
        const std::array<std::pair<std::uint32_t, std::uint32_t>, 3> edges = {{
            {a, b}, {b, c}, {c, a},
        }};
        for (const auto& [u, v] : edges) {
          const std::uint64_t dk = dir_edge_key(u, v);
          ++directed[dk];
          ++undirected[undir_edge_key(u, v)];
          edge_surf[dk] = s.global_id;
        }
      }
    }

    for (const auto& [dk, cnt] : directed) {
      const std::uint32_t u = static_cast<std::uint32_t>(dk >> 32);
      const std::uint32_t v = static_cast<std::uint32_t>(dk & 0xFFFFFFFFULL);
      const auto opp = directed.find(dir_edge_key(v, u));
      const std::int32_t opp_cnt = (opp != directed.end()) ? opp->second : 0;
      if (cnt > opp_cnt) {
        row.open_edges += static_cast<std::size_t>(cnt - opp_cnt);
        rep.open_edge_coords.push_back(
            OpenEdge{mesh.nodes[u], mesh.nodes[v], vol.global_id, edge_surf[dk]});
      }
    }
    for (const auto& [uk, cnt] : undirected) {
      if (cnt > 2) {
        ++row.non_manifold_edges;
      }
    }

    rep.total_open_edges += row.open_edges;
    rep.total_non_manifold_edges += row.non_manifold_edges;
    if (row.open_edges > 0) {
      const Vec3 loc = !rep.open_edge_coords.empty()
                           ? 0.5 * (rep.open_edge_coords.back().a +
                                    rep.open_edge_coords.back().b)
                           : Vec3{};
      rep.issues.push_back(VerifyIssue{
          Severity::Error, "open_edges", vol.global_id, loc,
          "Volume " + std::to_string(vol.global_id) + " has " +
              std::to_string(row.open_edges) + " open half-edge(s)",
          "Enable T-junction sealing or re-imprint with a larger fuzzy tolerance"});
    }
    if (row.non_manifold_edges > 0) {
      rep.issues.push_back(VerifyIssue{
          Severity::Error, "non_manifold_edges", vol.global_id, {},
          "Volume " + std::to_string(vol.global_id) + " has " +
              std::to_string(row.non_manifold_edges) + " non-manifold edge(s)",
          "Check CAD topology for self-touching or unmerged surfaces"});
    }
  }

  // 3. Internal BVH ray-parity leak test & faceted overlap check
  std::vector<VolumeBvh> v_bvhs;
  if (opts.ray_samples > 0 || opts.overlap_samples > 0) {
    v_bvhs.reserve(mesh.volumes.size());
    for (std::uint32_t vi = 0; vi < mesh.volumes.size(); ++vi) {
      v_bvhs.push_back(build_volume_bvh(mesh, vi));
    }
  }

  std::mt19937_64 rng(opts.seed);
  std::vector<std::uint32_t> scratch;

  if (opts.ray_samples > 0) {
    for (std::uint32_t vi = 0; vi < mesh.volumes.size(); ++vi) {
      if (opts.cancel.is_cancelled()) break;
      const VolumeBvh& vb = v_bvhs[vi];
      if (vb.bbox.empty()) continue;

      // Fire rays from outside the bounding box through random interior bbox points.
      // Any closed watertight volume MUST have an even number of crossings.
      const double offset = std::max(1.0, vb.bbox.diagonal() * 2.0);
      std::uniform_real_distribution<double> ux(vb.bbox.lo.x, vb.bbox.hi.x);
      std::uniform_real_distribution<double> uy(vb.bbox.lo.y, vb.bbox.hi.y);
      std::uniform_real_distribution<double> uz(vb.bbox.lo.z, vb.bbox.hi.z);

      for (std::size_t r = 0; r < opts.ray_samples; ++r) {
        const Vec3 target{ux(rng), uy(rng), uz(rng)};
        const Vec3 dir = random_unit_dir(rng);
        const Ray ray{target - dir * offset, dir};
        const std::size_t hits = count_ray_crossings(mesh, vb, ray, scratch);
        if ((hits % 2) != 0) {
          ++rep.volumes[vi].ray_parity_leaks;
        }
      }
      rep.total_ray_leaks += rep.volumes[vi].ray_parity_leaks;
      if (rep.volumes[vi].ray_parity_leaks > 0) {
        rep.issues.push_back(VerifyIssue{
            Severity::Error, "ray_parity_leak", mesh.volumes[vi].global_id,
            vb.bbox.center(),
            "Volume " + std::to_string(mesh.volumes[vi].global_id) + " had " +
                std::to_string(rep.volumes[vi].ray_parity_leaks) +
                " odd-parity ray leak(s) out of " +
                std::to_string(opts.ray_samples),
            "Inspect open edges or self-intersecting facets"});
      }
    }
  }

  if (opts.overlap_samples > 0 && mesh.volumes.size() >= 2) {
    std::vector<BBox> vboxes;
    vboxes.reserve(v_bvhs.size());
    for (const auto& vb : v_bvhs) vboxes.push_back(vb.bbox);
    Bvh top_bvh;
    top_bvh.build(vboxes);
    const auto cand_pairs = top_bvh.overlapping_pairs(vboxes);

    for (const auto& [ia, ib] : cand_pairs) {
      if (opts.cancel.is_cancelled()) break;
      const BBox& ba = v_bvhs[ia].bbox;
      const BBox& bb = v_bvhs[ib].bbox;
      const Vec3 lo{std::max(ba.lo.x, bb.lo.x), std::max(ba.lo.y, bb.lo.y),
                    std::max(ba.lo.z, bb.lo.z)};
      const Vec3 hi{std::min(ba.hi.x, bb.hi.x), std::min(ba.hi.y, bb.hi.y),
                    std::min(ba.hi.z, bb.hi.z)};
      if (lo.x >= hi.x || lo.y >= hi.y || lo.z >= hi.z) continue;

      std::uniform_real_distribution<double> ux(lo.x, hi.x);
      std::uniform_real_distribution<double> uy(lo.y, hi.y);
      std::uniform_real_distribution<double> uz(lo.z, hi.z);

      for (std::size_t s = 0; s < opts.overlap_samples; ++s) {
        const Vec3 pt{ux(rng), uy(rng), uz(rng)};
        const Ray ray{pt, random_unit_dir(rng)};
        const bool in_a = (count_ray_crossings(mesh, v_bvhs[ia], ray, scratch) % 2) == 1;
        if (!in_a) continue;
        const bool in_b = (count_ray_crossings(mesh, v_bvhs[ib], ray, scratch) % 2) == 1;
        if (in_b) {
          ++rep.total_faceted_overlaps;
          rep.issues.push_back(VerifyIssue{
              Severity::Error, "faceted_overlap", mesh.volumes[ia].global_id, pt,
              "Faceted overlap detected between volumes " +
                  std::to_string(mesh.volumes[ia].global_id) + " and " +
                  std::to_string(mesh.volumes[ib].global_id),
              "Run imprint_and_merge() with Priority or Split overlap policy"});
          break;
        }
      }
    }
  }

  rep.watertight = (rep.total_open_edges == 0 && rep.total_ray_leaks == 0);
  rep.passed = true;
  for (const auto& iss : rep.issues) {
    if (iss.severity == Severity::Error) {
      rep.passed = false;
      break;
    }
  }
  return rep;
}

std::string format_verify_report_text(const VerifyReport& r) {
  std::ostringstream out;
  out << "cad2dagmc Verification Report: " << (r.passed ? "PASSED" : "FAILED")
      << "\n";
  out << "  Volumes: " << r.total_volumes
      << "  Surfaces: " << r.total_surfaces
      << "  Triangles: " << r.total_triangles << "\n";
  out << "  Watertight: " << (r.watertight ? "YES" : "NO")
      << "  OpenEdges: " << r.total_open_edges
      << "  RayLeaks: " << r.total_ray_leaks
      << "  Overlaps: " << r.total_faceted_overlaps << "\n";
  for (const auto& iss : r.issues) {
    out << "  [" << severity_name(iss.severity) << "] " << iss.code << ": "
        << iss.message << "\n";
  }
  return out.str();
}

Status write_verify_report_json(const VerifyReport& r,
                                std::string_view filepath) {
  std::ofstream out{std::string(filepath)};
  if (!out) {
    return Status::err(ErrorCode::IoError, "Cannot write verify report JSON");
  }
  out << std::setprecision(12);
  out << "{\n";
  out << "  \"version\": 1,\n";
  out << "  \"passed\": " << (r.passed ? "true" : "false") << ",\n";
  out << "  \"watertight\": " << (r.watertight ? "true" : "false") << ",\n";
  out << "  \"total_volumes\": " << r.total_volumes << ",\n";
  out << "  \"total_surfaces\": " << r.total_surfaces << ",\n";
  out << "  \"total_triangles\": " << r.total_triangles << ",\n";
  out << "  \"total_open_edges\": " << r.total_open_edges << ",\n";
  out << "  \"total_ray_leaks\": " << r.total_ray_leaks << ",\n";
  out << "  \"total_faceted_overlaps\": " << r.total_faceted_overlaps << ",\n";
  out << "  \"issues\": [\n";
  for (std::size_t i = 0; i < r.issues.size(); ++i) {
    const auto& iss = r.issues[i];
    out << "    {\"severity\": \"" << severity_name(iss.severity)
        << "\", \"code\": \"" << json_escape(iss.code)
        << "\", \"entity_id\": " << iss.entity_id
        << ", \"message\": \"" << json_escape(iss.message) << "\"}";
    if (i + 1 < r.issues.size()) out << ",";
    out << "\n";
  }
  out << "  ]\n";
  out << "}\n";
  return Status::ok();
}

}  // namespace cad2dagmc::verify
