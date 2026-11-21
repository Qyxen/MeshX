// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/viewport_scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>

#include "cad2dagmc/core/predicates.hpp"
#include "cad2dagmc/gui/design_tokens.hpp"

namespace cad2dagmc::gui {
namespace {

Rgb palette_color(std::size_t idx) {
  static constexpr std::array<Rgb, 10> kPalette = {{
      {0.27f, 0.54f, 0.82f},
      {0.86f, 0.52f, 0.24f},
      {0.31f, 0.70f, 0.46f},
      {0.78f, 0.36f, 0.42f},
      {0.58f, 0.45f, 0.80f},
      {0.82f, 0.72f, 0.28f},
      {0.24f, 0.71f, 0.73f},
      {0.74f, 0.48f, 0.66f},
      {0.46f, 0.65f, 0.34f},
      {0.42f, 0.53f, 0.76f},
  }};
  return kPalette[idx % kPalette.size()];
}

Rgb mix_rgb(const Rgb& a, const Rgb& b, float t) {
  return Rgb{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

void push_line_vert(std::vector<float>& buf, const Vec3& p, const Rgb& c) {
  buf.push_back(static_cast<float>(p.x));
  buf.push_back(static_cast<float>(p.y));
  buf.push_back(static_cast<float>(p.z));
  buf.push_back(0.0f);
  buf.push_back(0.0f);
  buf.push_back(1.0f);
  buf.push_back(c.r);
  buf.push_back(c.g);
  buf.push_back(c.b);
}

Rgb resolve_color(ColorByMode mode,
                  std::uint32_t vol_id,
                  std::uint32_t surf_id,
                  bool has_open_edges,
                  const std::map<std::uint32_t, std::string>& vol_materials,
                  const std::map<std::uint32_t, std::string>& surf_bcs) {
  switch (mode) {
    case ColorByMode::Volume:
      return palette_color(vol_id);
    case ColorByMode::Material: {
      auto it = vol_materials.find(vol_id);
      if (it == vol_materials.end() || it->second.empty()) {
        return Rgb{0.62f, 0.65f, 0.70f};
      }
      return palette_color(std::hash<std::string>{}(it->second));
    }
    case ColorByMode::Status:
      return has_open_edges ? Rgb{0.88f, 0.30f, 0.30f} : Rgb{0.06f, 0.72f, 0.50f};
    case ColorByMode::BoundaryCondition: {
      auto it = surf_bcs.find(surf_id);
      if (it == surf_bcs.end() || it->second.empty()) return Rgb{0.72f, 0.76f, 0.82f};
      if (it->second == "reflecting") return Rgb{0.03f, 0.57f, 0.70f};
      if (it->second == "vacuum") return Rgb{0.55f, 0.36f, 0.96f};
      if (it->second == "white") return Rgb{0.96f, 0.62f, 0.04f};
      return Rgb{0.15f, 0.68f, 0.55f};
    }
  }
  return palette_color(vol_id);
}

}  // namespace

const char* backdrop_vertex_shader() {
  return R"(
#version 330 core
out float v_t;
void main() {
  vec2 pos[3] = vec2[](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
  vec2 p = pos[gl_VertexID];
  v_t = clamp(p.y * 0.5 + 0.5, 0.0, 1.0);
  gl_Position = vec4(p, 0.999, 1.0);
}
)";
}

const char* backdrop_fragment_shader() {
  return R"(
#version 330 core
in float v_t;
uniform vec3 u_bottom;
uniform vec3 u_top;
out vec4 frag_color;
void main() {
  frag_color = vec4(mix(u_bottom, u_top, v_t), 1.0);
}
)";
}

const char* scene_vertex_shader() {
  return R"(
#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_norm;
layout(location = 2) in vec3 a_col;
uniform mat4 u_mvp;
uniform int u_clip_enabled;
uniform vec4 u_clip_plane;
out vec3 v_pos;
out vec3 v_norm;
out vec3 v_col;
void main() {
  v_pos = a_pos;
  v_norm = a_norm;
  v_col = a_col;
  gl_ClipDistance[0] = (u_clip_enabled != 0) ? dot(vec4(a_pos, 1.0), u_clip_plane) : 1.0;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";
}

const char* scene_fragment_shader() {
  return R"(
#version 330 core
in vec3 v_pos;
in vec3 v_norm;
in vec3 v_col;
uniform vec3 u_eye;
uniform float u_alpha;
uniform int u_unlit;
uniform int u_use_override;
uniform vec3 u_override_col;
out vec4 frag_color;
void main() {
  if (u_use_override != 0) {
    frag_color = vec4(u_override_col, u_alpha);
    return;
  }
  if (u_unlit != 0) {
    frag_color = vec4(v_col, u_alpha);
    return;
  }
  vec3 n = normalize(v_norm);
  vec3 v = normalize(u_eye - v_pos);
  if (dot(n, v) < 0.0) n = -n;
  vec3 key_dir  = normalize(vec3(0.55, 0.45, 0.70));
  vec3 fill_dir = normalize(vec3(-0.65, -0.35, 0.40));
  vec3 rim_dir  = normalize(vec3(-0.20, 0.80, -0.45));
  float hemi = 0.24 + 0.08 * (0.5 + 0.5 * n.z);
  float key  = 0.52 * max(dot(n, key_dir), 0.0);
  float fill = 0.22 * max(dot(n, fill_dir), 0.0);
  float rim  = 0.14 * pow(1.0 - max(dot(n, v), 0.0), 2.5) * max(dot(n, rim_dir) * 0.5 + 0.5, 0.0);
  vec3 h = normalize(key_dir + v);
  float spec = 0.12 * pow(max(dot(n, h), 0.0), 28.0);
  vec3 lit = v_col * (hemi + key + fill) + vec3(rim + spec);
  frag_color = vec4(clamp(lit, 0.0, 1.0), u_alpha);
}
)";
}

ViewportVertexBuffers build_scene_buffers(
    const api::MeshBuffer& mesh,
    ColorByMode color_by,
    const std::map<std::uint32_t, std::string>& vol_materials,
    const std::map<std::uint32_t, std::string>& surf_bcs,
    const std::set<std::uint32_t>& selected_volumes,
    const std::set<std::uint32_t>& hidden_volumes,
    std::uint32_t hovered_volume,
    std::uint32_t selected_surface) {
  ViewportVertexBuffers out;
  out.triangles.reserve(mesh.triangles.size() * 27);
  const bool has_open = !mesh.open_edges.empty();

  for (std::size_t i = 0; i < mesh.triangles.size(); ++i) {
    const auto& t = mesh.triangles[i];
    const Vec3& a = mesh.nodes[t[0]];
    const Vec3& b = mesh.nodes[t[1]];
    const Vec3& c = mesh.nodes[t[2]];
    out.bbox.expand(a);
    out.bbox.expand(b);
    out.bbox.expand(c);

    const std::uint32_t vid =
        (i < mesh.tri_volume_ids.size()) ? mesh.tri_volume_ids[i] : 0;
    if (hidden_volumes.count(vid) != 0) continue;

    const std::uint32_t sid =
        (i < mesh.tri_surface_ids.size()) ? mesh.tri_surface_ids[i] : 0;
    Rgb col = resolve_color(color_by, vid, sid, has_open, vol_materials, surf_bcs);
    if (selected_surface != 0 && sid == selected_surface) {
      col = mix_rgb(col, Rgb{0.05f, 0.85f, 0.95f}, 0.65f);
    } else if (selected_volumes.count(vid) != 0) {
      col = mix_rgb(col, Rgb{0.98f, 0.78f, 0.18f}, 0.52f);
    } else if (hovered_volume != 0 && vid == hovered_volume) {
      col = mix_rgb(col, Rgb{1.0f, 1.0f, 1.0f}, 0.25f);
    }

    const Vec3 n = triangle_normal(a, b, c);
    for (const Vec3& p : {a, b, c}) {
      out.triangles.push_back(static_cast<float>(p.x));
      out.triangles.push_back(static_cast<float>(p.y));
      out.triangles.push_back(static_cast<float>(p.z));
      out.triangles.push_back(static_cast<float>(n.x));
      out.triangles.push_back(static_cast<float>(n.y));
      out.triangles.push_back(static_cast<float>(n.z));
      out.triangles.push_back(col.r);
      out.triangles.push_back(col.g);
      out.triangles.push_back(col.b);
    }
  }

  for (const auto& [p0, p1] : mesh.open_edges) {
    push_line_vert(out.open_edges, p0, Rgb{0.95f, 0.12f, 0.12f});
    push_line_vert(out.open_edges, p1, Rgb{0.95f, 0.12f, 0.12f});
  }
  return out;
}

std::vector<float> build_ground_grid(const BBox& bbox, bool dark_theme) {
  std::vector<float> out;
  const Vec3 ctr = bbox.empty() ? Vec3{0, 0, 0} : bbox.center();
  const double diag = bbox.empty() ? 20.0 : std::max(1.0, bbox.diagonal());
  const double z = bbox.empty() ? 0.0 : (bbox.lo.z - diag * 0.005);
  const double half = std::pow(10.0, std::floor(std::log10(diag))) * 2.0;
  const int steps = 10;
  const double step = (2.0 * half) / steps;

  const Tokens& tok = tokens_for(dark_theme ? ThemeMode::Dark : ThemeMode::Light);
  const Rgb minor_col = tok.grid_minor;
  const Rgb major_col = tok.grid_major;

  for (int i = -steps / 2; i <= steps / 2; ++i) {
    const Rgb c = (i == 0) ? major_col : minor_col;
    const double off = i * step;
    push_line_vert(out, {ctr.x - half, ctr.y + off, z}, c);
    push_line_vert(out, {ctr.x + half, ctr.y + off, z}, c);
    push_line_vert(out, {ctr.x + off, ctr.y - half, z}, c);
    push_line_vert(out, {ctr.x + off, ctr.y + half, z}, c);
  }
  return out;
}

std::vector<float> build_graveyard_wireframe(const BBox& bbox,
                                             double margin_fraction,
                                             double thickness) {
  std::vector<float> out;
  if (bbox.empty()) return out;

  const Vec3 ext = bbox.hi - bbox.lo;
  const double diag = std::max(1e-3, bbox.diagonal());
  const Vec3 pad{std::max(ext.x * margin_fraction, diag * 0.05),
                 std::max(ext.y * margin_fraction, diag * 0.05),
                 std::max(ext.z * margin_fraction, diag * 0.05)};
  const Vec3 in_lo = bbox.lo - pad;
  const Vec3 in_hi = bbox.hi + pad;
  const Vec3 thick{thickness, thickness, thickness};
  const Vec3 out_lo = in_lo - thick;
  const Vec3 out_hi = in_hi + thick;

  auto append_box = [&](const Vec3& lo, const Vec3& hi, const Rgb& c) {
    const std::array<Vec3, 8> p = {{
        {lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z},
        {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z},
        {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z},
        {lo.x, hi.y, hi.z}, {hi.x, hi.y, hi.z},
    }};
    static constexpr int kEdges[12][2] = {
        {0, 1}, {2, 3}, {4, 5}, {6, 7},
        {0, 2}, {1, 3}, {4, 6}, {5, 7},
        {0, 4}, {1, 5}, {2, 6}, {3, 7},
    };
    for (const auto& e : kEdges) {
      push_line_vert(out, p[e[0]], c);
      push_line_vert(out, p[e[1]], c);
    }
  };
  append_box(in_lo, in_hi, Rgb{0.85f, 0.47f, 0.02f});
  append_box(out_lo, out_hi, Rgb{0.96f, 0.62f, 0.04f});
  return out;
}

PickResult pick_mesh_ray(const api::MeshBuffer& mesh,
                         const Vec3& ray_origin,
                         const Vec3& ray_dir,
                         const std::set<std::uint32_t>& hidden_volumes,
                         bool clip_enabled,
                         const std::array<double, 4>& clip_plane) {
  PickResult best;
  double best_t = std::numeric_limits<double>::infinity();

  for (std::size_t i = 0; i < mesh.triangles.size(); ++i) {
    const std::uint32_t vid =
        (i < mesh.tri_volume_ids.size()) ? mesh.tri_volume_ids[i] : 0;
    if (hidden_volumes.count(vid) != 0) continue;

    const auto& tri = mesh.triangles[i];
    const Vec3& a = mesh.nodes[tri[0]];
    const Vec3& b = mesh.nodes[tri[1]];
    const Vec3& c = mesh.nodes[tri[2]];

    const Vec3 e1 = b - a;
    const Vec3 e2 = c - a;
    const Vec3 pvec = cross(ray_dir, e2);
    const double det = dot(e1, pvec);
    if (std::abs(det) < 1e-12) continue;

    const double inv_det = 1.0 / det;
    const Vec3 tvec = ray_origin - a;
    const double u = dot(tvec, pvec) * inv_det;
    if (u < 0.0 || u > 1.0) continue;

    const Vec3 qvec = cross(tvec, e1);
    const double v = dot(ray_dir, qvec) * inv_det;
    if (v < 0.0 || u + v > 1.0) continue;

    const double t = dot(e2, qvec) * inv_det;
    if (t <= 1e-6 || t >= best_t) continue;

    const Vec3 hit_pt = ray_origin + ray_dir * t;
    if (clip_enabled) {
      const double side = clip_plane[0] * hit_pt.x + clip_plane[1] * hit_pt.y +
                          clip_plane[2] * hit_pt.z + clip_plane[3];
      if (side < 0.0) continue;
    }

    best_t = t;
    best.hit = true;
    best.volume_id = vid;
    best.surface_id = (i < mesh.tri_surface_ids.size()) ? mesh.tri_surface_ids[i] : 0;
    best.hit_point = hit_pt;
  }
  return best;
}

}  // namespace cad2dagmc::gui
