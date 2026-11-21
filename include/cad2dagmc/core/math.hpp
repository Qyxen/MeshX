// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace cad2dagmc {

struct Vec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;

  constexpr double& operator[](int i) { return i == 0 ? x : (i == 1 ? y : z); }
  constexpr double operator[](int i) const {
    return i == 0 ? x : (i == 1 ? y : z);
  }
};

constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec3 operator-(Vec3 a) { return {-a.x, -a.y, -a.z}; }
constexpr Vec3 operator*(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
constexpr Vec3 operator*(double s, Vec3 a) { return a * s; }
constexpr Vec3 operator/(Vec3 a, double s) { return {a.x / s, a.y / s, a.z / s}; }

constexpr double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

constexpr Vec3 cross(Vec3 a, Vec3 b) {
  return {
      a.y * b.z - a.z * b.y,
      a.z * b.x - a.x * b.z,
      a.x * b.y - a.y * b.x,
  };
}

inline double length_sq(Vec3 a) { return dot(a, a); }
inline double length(Vec3 a) { return std::sqrt(length_sq(a)); }

inline Vec3 normalized(Vec3 a) {
  const double len = length(a);
  if (len <= 0.0) {
    return {0.0, 0.0, 0.0};
  }
  return a / len;
}

struct Rgb {
  float r = 0.7f;
  float g = 0.7f;
  float b = 0.7f;
};

struct Ray {
  Vec3 origin;
  Vec3 dir;  // Should be unit length.
};

struct BBox {
  Vec3 lo = {
      std::numeric_limits<double>::infinity(),
      std::numeric_limits<double>::infinity(),
      std::numeric_limits<double>::infinity(),
  };
  Vec3 hi = {
      -std::numeric_limits<double>::infinity(),
      -std::numeric_limits<double>::infinity(),
      -std::numeric_limits<double>::infinity(),
  };

  bool empty() const { return lo.x > hi.x || lo.y > hi.y || lo.z > hi.z; }

  void expand(Vec3 p) {
    lo.x = std::min(lo.x, p.x);
    lo.y = std::min(lo.y, p.y);
    lo.z = std::min(lo.z, p.z);
    hi.x = std::max(hi.x, p.x);
    hi.y = std::max(hi.y, p.y);
    hi.z = std::max(hi.z, p.z);
  }

  void expand_box(const BBox& other) {
    if (other.empty()) {
      return;
    }
    expand(other.lo);
    expand(other.hi);
  }

  void pad(double margin) {
    if (empty()) {
      return;
    }
    lo = {lo.x - margin, lo.y - margin, lo.z - margin};
    hi = {hi.x + margin, hi.y + margin, hi.z + margin};
  }

  Vec3 center() const { return 0.5 * (lo + hi); }
  Vec3 extent() const { return hi - lo; }
  double diagonal() const { return empty() ? 0.0 : length(hi - lo); }

  bool overlaps(const BBox& other) const {
    if (empty() || other.empty()) {
      return false;
    }
    return lo.x <= other.hi.x && hi.x >= other.lo.x &&
           lo.y <= other.hi.y && hi.y >= other.lo.y &&
           lo.z <= other.hi.z && hi.z >= other.lo.z;
  }

  // Slab intersection test on [t_min, t_max].
  bool intersect_ray(const Ray& ray, double t_min, double t_max) const {
    if (empty()) {
      return false;
    }
    for (int axis = 0; axis < 3; ++axis) {
      const double d = ray.dir[axis];
      if (std::abs(d) < 1e-15) {
        if (ray.origin[axis] < lo[axis] || ray.origin[axis] > hi[axis]) {
          return false;
        }
        continue;
      }
      double t0 = (lo[axis] - ray.origin[axis]) / d;
      double t1 = (hi[axis] - ray.origin[axis]) / d;
      if (t0 > t1) {
        std::swap(t0, t1);
      }
      t_min = std::max(t_min, t0);
      t_max = std::min(t_max, t1);
      if (t_max < t_min) {
        return false;
      }
    }
    return true;
  }
};

}  // namespace cad2dagmc
