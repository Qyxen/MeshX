// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/facet/faceting.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>

#include "cad2dagmc/core/predicates.hpp"
#include "cad2dagmc/facet/shared_edge_facet.hpp"

namespace cad2dagmc {
namespace {

constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;

std::uint64_t edge_key(std::uint32_t a, std::uint32_t b) {
  return (static_cast<std::uint64_t>(a) << 32) | b;
}

double resolve_effective_deflection(const geom::Model& model,
                                    const FacetingSpec& spec) {
  double defl =
      (spec.deflection > 0.0) ? spec.deflection : model.tolerances().deflection;
  // Most-restrictive-wins across per-volume and per-surface overrides so
  // shared edges remain conformal across the single OCCT mesh pass.
  for (const auto& [_, ov] : spec.per_volume) {
    if (ov.deflection > 0.0) {
      defl = std::min(defl, ov.deflection);
    }
  }
  for (const auto& [_, ov] : spec.per_surface) {
    if (ov.deflection > 0.0) {
      defl = std::min(defl, ov.deflection);
    }
  }
  return std::max(1e-9, defl);
}

double resolve_effective_angular(const FacetingSpec& spec) {
  double ang = (spec.angular_deg > 0.0) ? spec.angular_deg : 15.0;
  for (const auto& [_, ov] : spec.per_volume) {
    if (ov.angular_deg > 0.0) {
      ang = std::min(ang, ov.angular_deg);
    }
  }
  for (const auto& [_, ov] : spec.per_surface) {
    if (ov.angular_deg > 0.0) {
      ang = std::min(ang, ov.angular_deg);
    }
  }
  return std::clamp(ang, 1.0, 60.0);
}

double min_tri_angle_deg(Vec3 a, Vec3 b, Vec3 c) {
  const Vec3 e0 = b - a;
  const Vec3 e1 = c - b;
  const Vec3 e2 = a - c;
  const double l0 = length(e0);
  const double l1 = length(e1);
  const double l2 = length(e2);
  if (l0 <= 1e-15 || l1 <= 1e-15 || l2 <= 1e-15) {
    return 0.0;
  }
  auto angle_between = [](Vec3 u, Vec3 v, double lu, double lv) {
    const double cs = std::clamp(dot(u, v) / (lu * lv), -1.0, 1.0);
    return std::acos(cs) * kRadToDeg;
  };
  const double a0 = angle_between(e0, -e2, l0, l2);
  const double a1 = angle_between(e1, -e0, l1, l0);
  const double a2 = angle_between(e2, -e1, l2, l1);
  return std::min({a0, a1, a2});
}

}  // namespace

FacetingSpec make_faceting_spec(FacetPreset preset, double model_diagonal) {
  const double diag =
      (std::isfinite(model_diagonal) && model_diagonal > 0.0) ? model_diagonal : 10.0;
  FacetingSpec spec;
  switch (preset) {
    case FacetPreset::Coarse:
      spec.deflection = std::max(1e-7, diag * 5e-3);
      spec.angular_deg = 25.0;
      break;
    case FacetPreset::Medium:
      spec.deflection = std::max(1e-8, diag * 1e-3);
      spec.angular_deg = 15.0;
      break;
    case FacetPreset::Fine:
      spec.deflection = std::max(1e-9, diag * 2e-4);
      spec.angular_deg = 8.0;
      break;
  }
  return spec;
}

std::size_t seal_volume_tjunctions(FacetModel& mesh,
                                   std::uint32_t vol_idx,
                                   double edge_tol,
                                   int max_passes) {
  std::size_t total_splits = 0;
  const double tol2 = edge_tol * edge_tol;

  for (int pass = 0; pass < max_passes; ++pass) {
    std::unordered_map<std::uint64_t, std::int32_t> directed;
    for (std::uint32_t si : mesh.volumes[vol_idx].surf_indices) {
      const FacetSurface& s = mesh.surfaces[si];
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

    std::vector<std::uint32_t> open_verts;
    std::unordered_set<std::uint32_t> seen;
    for (const auto& [k, cnt] : directed) {
      const std::uint32_t u = static_cast<std::uint32_t>(k >> 32);
      const std::uint32_t v = static_cast<std::uint32_t>(k & 0xFFFFFFFFULL);
      const auto it = directed.find(edge_key(v, u));
      if (cnt > (it != directed.end() ? it->second : 0)) {
        if (seen.insert(u).second) open_verts.push_back(u);
        if (seen.insert(v).second) open_verts.push_back(v);
      }
    }
    if (open_verts.empty()) {
      break;
    }

    bool any_split = false;
    for (std::uint32_t si : mesh.volumes[vol_idx].surf_indices) {
      FacetSurface& s = mesh.surfaces[si];
      const bool rev = (s.rev_vol == static_cast<std::int32_t>(vol_idx));
      std::vector<std::array<std::uint32_t, 3>> next_tris;
      next_tris.reserve(s.tris.size());

      for (const auto& t : s.tris) {
        bool split = false;
        for (int e = 0; e < 3 && !split; ++e) {
          const std::uint32_t u = t[static_cast<std::size_t>(e)];
          const std::uint32_t v = t[static_cast<std::size_t>((e + 1) % 3)];
          const std::uint32_t opp = t[static_cast<std::size_t>((e + 2) % 3)];
          const std::uint32_t du = rev ? v : u;
          const std::uint32_t dv = rev ? u : v;
          const auto it_rev = directed.find(edge_key(dv, du));
          const std::int32_t rev_cnt = (it_rev != directed.end()) ? it_rev->second : 0;
          if (directed[edge_key(du, dv)] <= rev_cnt) {
            continue;
          }

          const Vec3& A = mesh.nodes[u];
          const Vec3& B = mesh.nodes[v];
          const Vec3 AB = B - A;
          const double len2 = length_sq(AB);
          if (len2 <= 1e-24) {
            continue;
          }

          std::uint32_t best_w = std::numeric_limits<std::uint32_t>::max();
          double best_d2 = tol2;
          for (std::uint32_t w : open_verts) {
            if (w == u || w == v || w == opp) continue;
            const Vec3& P = mesh.nodes[w];
            const double proj = dot(P - A, AB) / len2;
            if (proj <= 1e-4 || proj >= 1.0 - 1e-4) continue;
            const double d2 = length_sq(P - (A + AB * proj));
            if (d2 <= best_d2) {
              best_d2 = d2;
              best_w = w;
            }
          }
          if (best_w != std::numeric_limits<std::uint32_t>::max()) {
            next_tris.push_back({u, best_w, opp});
            next_tris.push_back({best_w, v, opp});
            ++total_splits;
            any_split = true;
            split = true;
          }
        }
        if (!split) {
          next_tris.push_back(t);
        }
      }
      s.tris.swap(next_tris);
    }
    if (!any_split) {
      break;
    }
  }
  return total_splits;
}

std::size_t orient_volumes_outward(FacetModel& mesh) {
  std::size_t flipped = 0;
  for (std::uint32_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    if (volume_signed_volume(mesh, vi) < -1e-12) {
      ++flipped;
      for (std::uint32_t si : mesh.volumes[vi].surf_indices) {
        FacetSurface& s = mesh.surfaces[si];
        if (s.rev_vol < 0) {
          for (auto& t : s.tris) {
            std::swap(t[1], t[2]);
          }
        } else if (s.fwd_vol == static_cast<std::int32_t>(vi)) {
          std::swap(s.fwd_vol, s.rev_vol);
        }
      }
    }
  }
  return flipped;
}

FacetingQuality compute_facet_quality(const FacetModel& mesh) {
  FacetingQuality q;
  q.min_edge_length = std::numeric_limits<double>::infinity();
  q.min_area = std::numeric_limits<double>::infinity();
  q.min_angle_deg = 180.0;

  for (const FacetSurface& s : mesh.surfaces) {
    for (const auto& t : s.tris) {
      ++q.total_triangles;
      const Vec3& a = mesh.nodes[t[0]];
      const Vec3& b = mesh.nodes[t[1]];
      const Vec3& c = mesh.nodes[t[2]];
      const double area = triangle_area(a, b, c);
      if (area <= 1e-18) {
        ++q.degenerate_triangles;
      }
      q.min_area = std::min(q.min_area, area);
      const double l0 = length(b - a);
      const double l1 = length(c - b);
      const double l2 = length(a - c);
      q.min_edge_length = std::min({q.min_edge_length, l0, l1, l2});
      q.max_edge_length = std::max({q.max_edge_length, l0, l1, l2});
      q.min_angle_deg = std::min(q.min_angle_deg, min_tri_angle_deg(a, b, c));
    }
  }
  if (q.total_triangles == 0) {
    q.min_edge_length = 0.0;
    q.min_area = 0.0;
    q.min_angle_deg = 0.0;
  }
  return q;
}

AccuracyReport audit_faceting_accuracy(const geom::Model& geom_model,
                                       const FacetModel& facet_model) {
  AccuracyReport rep;
  const std::size_t n = std::min(geom_model.volumes().size(),
                                 facet_model.volumes.size());
  rep.volumes.reserve(n);
  for (std::size_t i = 0; i < n; ++i) {
    const double cad_v = geom_model.volumes()[i].volume;
    const double fac_v =
        volume_signed_volume(facet_model, static_cast<std::uint32_t>(i));
    const double rel = (cad_v > 1e-15) ? std::abs(fac_v - cad_v) / cad_v : 0.0;
    rep.volumes.push_back(
        VolumeAccuracy{geom_model.volumes()[i].id, cad_v, fac_v, rel});
    rep.max_rel_volume_error = std::max(rep.max_rel_volume_error, rel);
  }
  return rep;
}

Result<FacetingResult> facet_geom_model(const geom::Model& model,
                                        const FacetingSpec& spec) {
  if (model.empty()) {
    return Result<FacetingResult>::err(ErrorCode::InvalidArgument,
                                       "Cannot facet an empty geom::Model");
  }
  if (spec.cancel.is_cancelled()) {
    return Result<FacetingResult>::err(ErrorCode::Cancelled, "Faceting cancelled");
  }

  report_progress(spec.progress, 0.1, "Running shared-edge OCCT tessellation");
  SharedEdgeFacetParams params;
  params.linear_deflection = resolve_effective_deflection(model, spec);
  params.angular_deflection_deg = resolve_effective_angular(spec);
  params.relative = spec.relative;
  params.parallel = spec.parallel;

  std::vector<std::string> mats;
  mats.reserve(model.volumes().size());
  for (const auto& v : model.volumes()) {
    mats.push_back(v.material);
  }

  auto raw = facet_occt_shared_edge(model.compound(), params, mats);
  if (raw.is_err()) {
    return Result<FacetingResult>::err(raw.error().code, raw.error().message);
  }

  FacetingResult out;
  out.model = std::move(raw.value().model);
  out.edge_mismatches = raw.value().edge_mismatches;

  // Carry over persistent IDs, names, materials, and surface BCs from geom::Model.
  for (std::size_t i = 0;
       i < std::min(out.model.volumes.size(), model.volumes().size()); ++i) {
    out.model.volumes[i].global_id = model.volumes()[i].id.value;
    out.model.volumes[i].name = model.volumes()[i].name;
    out.model.volumes[i].material = model.volumes()[i].material;
  }
  for (std::size_t i = 0;
       i < std::min(out.model.surfaces.size(), model.surfaces().size()); ++i) {
    out.model.surfaces[i].global_id = model.surfaces()[i].id.value;
    out.model.surfaces[i].bc = model.surfaces()[i].bc;
  }

  // Fallback T-junction sealing only if any volume has open edges.
  if (spec.auto_seal_fallback) {
    report_progress(spec.progress, 0.7, "Checking watertightness");
    const double seal_tol =
        (spec.seal_tol > 0.0) ? spec.seal_tol : model.tolerances().seal;
    for (std::uint32_t vi = 0; vi < out.model.volumes.size(); ++vi) {
      if (count_volume_open_edges(out.model, vi) > 0) {
        out.sealed_tjunctions += seal_volume_tjunctions(out.model, vi, seal_tol);
      }
    }
  }

  out.flipped_volumes = orient_volumes_outward(out.model);
  out.quality = compute_facet_quality(out.model);
  out.accuracy = audit_faceting_accuracy(model, out.model);
  report_progress(spec.progress, 1.0, "Faceting complete");
  return Result<FacetingResult>::ok(std::move(out));
}

}  // namespace cad2dagmc
