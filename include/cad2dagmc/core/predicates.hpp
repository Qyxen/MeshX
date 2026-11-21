// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cmath>
#include <optional>

#include "cad2dagmc/core/math.hpp"

namespace cad2dagmc {

// Positive when d lies on the positive side of plane (a, b, c) by right-hand rule.
constexpr double orient3d(Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
  return dot(cross(b - a, c - a), d - a);
}

// Signed volume of tetrahedron (origin, a, b, c). Summed over a closed,
// outward-oriented triangle mesh, this gives the mesh's enclosed volume.
constexpr double signed_tet_volume(Vec3 a, Vec3 b, Vec3 c) {
  return dot(a, cross(b, c)) / 6.0;
}

inline double triangle_area(Vec3 a, Vec3 b, Vec3 c) {
  return 0.5 * length(cross(b - a, c - a));
}

inline Vec3 triangle_normal(Vec3 a, Vec3 b, Vec3 c) {
  return normalized(cross(b - a, c - a));
}

// Moller-Trumbore ray/triangle intersection. Returns hit distance t >= t_min.
inline std::optional<double> ray_triangle_intersect(
    const Ray& ray, Vec3 a, Vec3 b, Vec3 c, double t_min = 1e-12) {
  const Vec3 e1 = b - a;
  const Vec3 e2 = c - a;
  const Vec3 pvec = cross(ray.dir, e2);
  const double det = dot(e1, pvec);
  if (std::abs(det) < 1e-15) {
    return std::nullopt;
  }

  const double inv_det = 1.0 / det;
  const Vec3 tvec = ray.origin - a;
  const double u = dot(tvec, pvec) * inv_det;
  if (u < 0.0 || u > 1.0) {
    return std::nullopt;
  }

  const Vec3 qvec = cross(tvec, e1);
  const double v = dot(ray.dir, qvec) * inv_det;
  if (v < 0.0 || u + v > 1.0) {
    return std::nullopt;
  }

  const double t = dot(e2, qvec) * inv_det;
  if (t < t_min) {
    return std::nullopt;
  }
  return t;
}

}  // namespace cad2dagmc
