// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/render/camera.hpp"

#include <algorithm>
#include <cmath>

namespace cad2dagmc::render {
namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
}  // namespace

void OrbitCamera::fit_bbox(const BBox& box) {
  if (box.empty()) {
    target_ = {0.0, 0.0, 0.0};
    distance_ = 20.0f;
    return;
  }
  target_ = box.center();
  const double diag = std::max(1e-3, box.diagonal());
  distance_ = static_cast<float>(diag * 1.4);
}

void OrbitCamera::focus_point(const Vec3& pt, float radius) {
  target_ = pt;
  distance_ = std::clamp(radius * 2.5f, 1e-2f, 1e6f);
}

void OrbitCamera::orbit(float dx_pixels, float dy_pixels) {
  yaw_rad_ -= dx_pixels * 0.008f;
  pitch_rad_ = std::clamp(pitch_rad_ + dy_pixels * 0.008f, -1.569f, 1.569f);
}

void OrbitCamera::pan(float dx_pixels, float dy_pixels) {
  const Vec3 eye = eye_position();
  const Vec3 fwd = normalized(target_ - eye);
  const Vec3 right = normalized(cross(fwd, Vec3{0.0, 0.0, 1.0}));
  const Vec3 up = cross(right, fwd);
  const double scale = static_cast<double>(distance_) * 0.0015;
  target_ = target_ - right * (dx_pixels * scale) + up * (dy_pixels * scale);
}

void OrbitCamera::zoom(float wheel_steps) {
  const float factor = std::pow(0.88f, wheel_steps);
  distance_ = std::clamp(distance_ * factor, 1e-3f, 1e6f);
}

void OrbitCamera::zoom_towards(float wheel_steps, const Vec3& anchor) {
  const float factor = std::pow(0.88f, wheel_steps);
  const float new_dist = std::clamp(distance_ * factor, 1e-3f, 1e6f);
  const double scale = static_cast<double>(new_dist) / std::max(1e-6f, distance_);
  target_ = anchor + (target_ - anchor) * scale;
  distance_ = new_dist;
}

void OrbitCamera::set_standard_view(float yaw_deg, float pitch_deg) {
  yaw_rad_ = yaw_deg * kDegToRad;
  pitch_rad_ = std::clamp(pitch_deg * kDegToRad, -1.569f, 1.569f);
}

Vec3 OrbitCamera::eye_position() const {
  const double cp = std::cos(pitch_rad_);
  const double sp = std::sin(pitch_rad_);
  const double cy = std::cos(yaw_rad_);
  const double sy = std::sin(yaw_rad_);
  return target_ + Vec3{distance_ * cp * cy, distance_ * cp * sy, distance_ * sp};
}

std::array<float, 16> OrbitCamera::view_matrix() const {
  const Vec3 eye = eye_position();
  const Vec3 f = normalized(target_ - eye);
  const Vec3 s = normalized(cross(f, Vec3{0.0, 0.0, 1.0}));
  const Vec3 u = cross(s, f);

  return {
      static_cast<float>(s.x),  static_cast<float>(u.x),  static_cast<float>(-f.x), 0.0f,
      static_cast<float>(s.y),  static_cast<float>(u.y),  static_cast<float>(-f.y), 0.0f,
      static_cast<float>(s.z),  static_cast<float>(u.z),  static_cast<float>(-f.z), 0.0f,
      static_cast<float>(-dot(s, eye)),
      static_cast<float>(-dot(u, eye)),
      static_cast<float>(dot(f, eye)),
      1.0f,
  };
}

std::array<float, 16> OrbitCamera::projection_matrix(float aspect) const {
  const float a = std::max(0.1f, aspect);
  const float near_p = std::max(1e-4f, distance_ * 0.005f);
  const float far_p = std::max(100.0f, distance_ * 20.0f);
  if (orthographic_) {
    const float half_h = distance_ * std::tan(fov_deg_ * 0.5f * kDegToRad);
    const float half_w = half_h * a;
    const float ortho_far = std::max(100.0f, distance_ * 20.0f);
    const float ortho_near = -ortho_far;
    const float fn = 1.0f / (ortho_far - ortho_near);
    return {
        1.0f / half_w, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f / half_h, 0.0f, 0.0f,
        0.0f, 0.0f, -2.0f * fn, 0.0f,
        0.0f, 0.0f, -(ortho_far + ortho_near) * fn, 1.0f,
    };
  }
  const float f = 1.0f / std::tan(fov_deg_ * 0.5f * kDegToRad);
  const float nf = 1.0f / (near_p - far_p);
  return {
      f / a, 0.0f, 0.0f, 0.0f,
      0.0f,  f,    0.0f, 0.0f,
      0.0f,  0.0f, (far_p + near_p) * nf, -1.0f,
      0.0f,  0.0f, 2.0f * far_p * near_p * nf, 0.0f,
  };
}

}  // namespace cad2dagmc::render
