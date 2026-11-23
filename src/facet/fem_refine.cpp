// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/facet/faceting.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace meshx {
namespace {

double tet4_scaled_jacobian(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) {
  // Knupp scaled Jacobian using vertex edge vectors at corner a, normalized across all 4 vertices.
  auto corner_sj = [](const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3) -> double {
    const Vec3 e1 = p1 - p0;
    const Vec3 e2 = p2 - p0;
    const Vec3 e3 = p3 - p0;
    const double l1 = length(e1);
    const double l2 = length(e2);
    const double l3 = length(e3);
    const double denom = l1 * l2 * l3;
    if (denom <= 1e-24) return 0.0;
    // Regular tetrahedron has scaled determinant sqrt(2)/2 -> scale by sqrt(2) so regular tet == 1.0.
    constexpr double kSqrt2 = 1.4142135623730950488;
    return kSqrt2 * dot(cross(e1, e2), e3) / denom;
  };
  return std::min({corner_sj(a, b, c, d), corner_sj(b, a, d, c),
                   corner_sj(c, d, a, b), corner_sj(d, c, b, a)});
}

}  // namespace

std::pair<double, std::size_t> volume_tet4_scaled_jacobian(const FacetModel& mesh,
                                                           std::uint32_t vol_idx) {
  if (vol_idx >= mesh.volumes.size() || mesh.volumes[vol_idx].tets.empty()) {
    return {1.0, 0};
  }
  double min_sj = std::numeric_limits<double>::infinity();
  std::size_t inverted = 0;
  for (const auto& t : mesh.volumes[vol_idx].tets) {
    if (t[0] >= mesh.nodes.size() || t[1] >= mesh.nodes.size() ||
        t[2] >= mesh.nodes.size() || t[3] >= mesh.nodes.size()) {
      continue;
    }
    const double sj = tet4_scaled_jacobian(mesh.nodes[t[0]], mesh.nodes[t[1]],
                                           mesh.nodes[t[2]], mesh.nodes[t[3]]);
    if (sj <= 0.0) ++inverted;
    min_sj = std::min(min_sj, sj);
  }
  if (!std::isfinite(min_sj)) min_sj = 1.0;
  return {min_sj, inverted};
}

Result<AutoRefineResult> auto_refine_geom_model(const geom::Model& model,
                                                const FacetingSpec& base_spec,
                                                const AutoRefineOptions& opts) {
  if (model.empty()) {
    return Result<AutoRefineResult>::err(ErrorCode::InvalidArgument,
                                         "Cannot auto-refine an empty geom::Model");
  }
  const int max_iters = std::max(1, opts.max_iters);
  const double diag = std::max(1e-6, model.bbox().diagonal());
  const double factor = std::clamp(opts.refine_factor, 0.15, 0.85);
  const double size_floor = (opts.min_size_floor > 0.0) ? opts.min_size_floor : (diag * 1e-4);
  const double defl_floor = std::max(1e-9, diag * 1e-5);

  FacetingSpec cur_spec = base_spec;
  double base_max_size = (cur_spec.max_mesh_size > 0.0)
                             ? cur_spec.max_mesh_size
                             : (diag * 0.15);
  double base_defl = (cur_spec.deflection > 0.0)
                         ? cur_spec.deflection
                         : std::max(model.tolerances().deflection, diag * 1e-3);

  AutoRefineResult out;
  std::set<VolumeId> touched_vols;
  std::set<SurfaceId> touched_surfs;

  for (int iter = 0; iter < max_iters; ++iter) {
    if (cur_spec.cancel.is_cancelled()) {
      return Result<AutoRefineResult>::err(ErrorCode::Cancelled, "Auto-refine cancelled");
    }
    auto fres = facet_geom_model(model, cur_spec);
    if (fres.is_err()) {
      return Result<AutoRefineResult>::err(fres.error().code, fres.error().message);
    }

    out.faceting = std::move(fres.value());
    out.iterations_run = iter + 1;

    const FacetModel& fm = out.faceting.model;
    std::set<std::size_t> bad_vol_indices;
    out.total_open_edges = 0;
    out.min_scaled_jacobian = 1.0;
    out.inverted_tets = 0;

    for (std::size_t vi = 0; vi < fm.volumes.size(); ++vi) {
      const std::size_t oe = count_volume_open_edges(fm, static_cast<std::uint32_t>(vi));
      out.total_open_edges += oe;
      if (oe > 0) bad_vol_indices.insert(vi);

      if (vi < out.faceting.accuracy.volumes.size() &&
          out.faceting.accuracy.volumes[vi].rel_volume_error > opts.max_rel_volume_error) {
        bad_vol_indices.insert(vi);
      }

      if (cur_spec.generate_volume_tets) {
        const auto [sj, inv] = volume_tet4_scaled_jacobian(fm, static_cast<std::uint32_t>(vi));
        out.min_scaled_jacobian = std::min(out.min_scaled_jacobian, sj);
        out.inverted_tets += inv;
        if (inv > 0 || sj < opts.min_scaled_jacobian) {
          bad_vol_indices.insert(vi);
        }
      }
    }

    if (bad_vol_indices.empty()) {
      out.converged = true;
      break;
    }

    // Tighten sizing/deflection/angle only on offending volumes and their bounding surfaces.
    bool any_tightened = false;
    double step_factor = factor;
    if (out.faceting.accuracy.max_rel_volume_error > opts.max_rel_volume_error &&
        opts.max_rel_volume_error > 0.0) {
      step_factor = std::min(
          factor, std::max(0.25, 0.5 * opts.max_rel_volume_error /
                                     out.faceting.accuracy.max_rel_volume_error));
    }
    const double cur_ang = (cur_spec.angular_deg > 0.0) ? cur_spec.angular_deg : 15.0;
    const double next_ang = std::max(5.0, cur_ang * 0.72);
    if (next_ang < cur_ang - 1e-6) {
      cur_spec.angular_deg = next_ang;
      any_tightened = true;
    }

    for (std::size_t vi : bad_vol_indices) {
      if (vi >= model.volumes().size()) continue;
      const VolumeId vid = model.volumes()[vi].id;
      FacetingOverride& vov = cur_spec.per_volume[vid];
      const double cur_v_max = (vov.max_mesh_size > 0.0) ? vov.max_mesh_size : base_max_size;
      const double next_v_max = std::max(size_floor, cur_v_max * step_factor);
      if (next_v_max < cur_v_max - 1e-12) {
        vov.max_mesh_size = next_v_max;
        any_tightened = true;
      }
      const double cur_v_def = (vov.deflection > 0.0) ? vov.deflection : base_defl;
      const double next_v_def = std::max(defl_floor, cur_v_def * step_factor);
      if (next_v_def < cur_v_def - 1e-12) {
        vov.deflection = next_v_def;
        any_tightened = true;
      }
      touched_vols.insert(vid);

      if (vi < fm.volumes.size()) {
        for (std::uint32_t si : fm.volumes[vi].surf_indices) {
          if (si >= model.surfaces().size()) continue;
          const SurfaceId sid = model.surfaces()[si].id;
          FacetingOverride& sov = cur_spec.per_surface[sid];
          const double cur_s_max = (sov.max_mesh_size > 0.0) ? sov.max_mesh_size : cur_v_max;
          const double next_s_max = std::max(size_floor, cur_s_max * step_factor);
          if (next_s_max < cur_s_max - 1e-12) {
            sov.max_mesh_size = next_s_max;
            any_tightened = true;
          }
          const double cur_s_def = (sov.deflection > 0.0) ? sov.deflection : cur_v_def;
          const double next_s_def = std::max(defl_floor, cur_s_def * step_factor);
          if (next_s_def < cur_s_def - 1e-12) {
            sov.deflection = next_s_def;
            any_tightened = true;
          }
          touched_surfs.insert(sid);
        }
      }
    }

    // If running OCCT and deflection tightened, propagate tighter min into global spec too.
    if (cur_spec.backend == MesherBackend::Occt) {
      double min_d = base_defl;
      for (const auto& [_, ov] : cur_spec.per_volume) {
        if (ov.deflection > 0.0) min_d = std::min(min_d, ov.deflection);
      }
      cur_spec.deflection = min_d;
    }
    if (!any_tightened) break;
  }

  out.refined_volumes.assign(touched_vols.begin(), touched_vols.end());
  out.refined_surfaces.assign(touched_surfs.begin(), touched_surfs.end());
  return Result<AutoRefineResult>::ok(std::move(out));
}

}  // namespace meshx
