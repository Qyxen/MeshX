// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/facet/faceted_model.hpp"

#include <unordered_map>

#include "cad2dagmc/core/predicates.hpp"

namespace cad2dagmc {

namespace {
std::uint64_t edge_key(std::uint32_t a, std::uint32_t b) {
  return (static_cast<std::uint64_t>(a) << 32) | b;
}
}  // namespace

std::size_t count_volume_open_edges(const FacetModel& model,
                                    std::uint32_t vol_idx) {
  std::unordered_map<std::uint64_t, std::int32_t> directed;
  for (std::uint32_t si : model.volumes[vol_idx].surf_indices) {
    const FacetSurface& s = model.surfaces[si];
    const bool rev = (s.rev_vol == static_cast<std::int32_t>(vol_idx));
    for (const auto& t : s.tris) {
      const std::uint32_t a = t[0];
      const std::uint32_t b = rev ? t[2] : t[1];
      const std::uint32_t c = rev ? t[1] : t[2];
      ++directed[edge_key(a, b)];
      ++directed[edge_key(b, c)];
      ++directed[edge_key(c, a)];
    }
  }

  std::size_t open = 0;
  for (const auto& [key, count] : directed) {
    const std::uint32_t u = static_cast<std::uint32_t>(key >> 32);
    const std::uint32_t v = static_cast<std::uint32_t>(key & 0xFFFFFFFFULL);
    const auto opp = directed.find(edge_key(v, u));
    const std::int32_t opp_count = (opp != directed.end()) ? opp->second : 0;
    if (count > opp_count) {
      open += static_cast<std::size_t>(count - opp_count);
    }
  }
  return open;
}

double volume_signed_volume(const FacetModel& model, std::uint32_t vol_idx) {
  double total = 0.0;
  for (std::uint32_t si : model.volumes[vol_idx].surf_indices) {
    const FacetSurface& s = model.surfaces[si];
    const bool rev = (s.rev_vol == static_cast<std::int32_t>(vol_idx));
    for (const auto& t : s.tris) {
      const Vec3& p0 = model.nodes[t[0]];
      const Vec3& p1 = model.nodes[rev ? t[2] : t[1]];
      const Vec3& p2 = model.nodes[rev ? t[1] : t[2]];
      total += signed_tet_volume(p0, p1, p2);
    }
  }
  return total;
}

std::size_t total_tetrahedra(const FacetModel& model) {
  std::size_t n = 0;
  for (const auto& v : model.volumes) n += v.tets.size();
  return n;
}

std::vector<std::pair<Vec3, Vec3>> collect_open_edge_segments(const FacetModel& model) {
  std::vector<std::pair<Vec3, Vec3>> out;
  for (std::uint32_t vi = 0; vi < model.volumes.size(); ++vi) {
    std::unordered_map<std::uint64_t, std::int32_t> directed;
    for (std::uint32_t si : model.volumes[vi].surf_indices) {
      if (si >= model.surfaces.size()) continue;
      const FacetSurface& s = model.surfaces[si];
      const bool rev = (s.rev_vol == static_cast<std::int32_t>(vi));
      for (const auto& t : s.tris) {
        const std::uint32_t a = t[0], b = rev ? t[2] : t[1], c = rev ? t[1] : t[2];
        ++directed[edge_key(a, b)]; ++directed[edge_key(b, c)]; ++directed[edge_key(c, a)];
      }
    }
    for (const auto& [key, count] : directed) {
      const std::uint32_t u = static_cast<std::uint32_t>(key >> 32);
      const std::uint32_t v = static_cast<std::uint32_t>(key & 0xFFFFFFFFULL);
      const auto opp = directed.find(edge_key(v, u));
      const std::int32_t opp_count = (opp != directed.end()) ? opp->second : 0;
      if (count > opp_count && u < model.nodes.size() && v < model.nodes.size()) {
        out.emplace_back(model.nodes[u], model.nodes[v]);
      }
    }
  }
  return out;
}

}  // namespace cad2dagmc
