// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/viewport_scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <unordered_map>

#include "cad2dagmc/core/predicates.hpp"
#include "cad2dagmc/gui/design_tokens.hpp"

namespace cad2dagmc::gui {
namespace {

Rgb palette_color(std::size_t idx) {
  static constexpr std::array<Rgb, 10> kPalette = {{
      {0.34f, 0.65f, 0.94f}, {0.95f, 0.60f, 0.28f}, {0.36f, 0.80f, 0.55f},
      {0.91f, 0.43f, 0.49f}, {0.68f, 0.54f, 0.92f}, {0.93f, 0.80f, 0.34f},
      {0.28f, 0.82f, 0.84f}, {0.86f, 0.55f, 0.78f}, {0.56f, 0.78f, 0.38f},
      {0.48f, 0.62f, 0.90f},
  }};
  return kPalette[idx % kPalette.size()];
}

// Deterministic FNV-1a hash for stable material colors across runs (GUI-4.4 / R5).
std::size_t fnv1a_hash(std::string_view s) {
  std::uint64_t h = 14695981039346656037ULL;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return static_cast<std::size_t>(h);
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
    case ColorByMode::CadColor:
      return palette_color(vol_id);
    case ColorByMode::Material: {
      auto it = vol_materials.find(vol_id);
      if (it == vol_materials.end() || it->second.empty()) {
        // Distinct amber highlight for unassigned materials (GUI-4.4)
        return Rgb{0.92f, 0.68f, 0.22f};
      }
      return palette_color(fnv1a_hash(it->second));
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

std::uint64_t edge_key(std::uint32_t a, std::uint32_t b) {
  const std::uint32_t lo = std::min(a, b);
  const std::uint32_t hi = std::max(a, b);
  return (static_cast<std::uint64_t>(lo) << 32) | hi;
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
bool u_col_discard(vec3 c) { return c.r < -0.5; }
void main() {
  if (u_col_discard(v_col)) discard;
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
  vec3 up_ref = (abs(v.z) < 0.98) ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
  vec3 r_cam = normalize(cross(up_ref, v)), u_cam = cross(v, r_cam);
  vec3 key_dir  = normalize(v * 0.78 + r_cam * 0.42 + u_cam * 0.46);
  vec3 fill_dir = normalize(v * 0.35 - r_cam * 0.72 - u_cam * 0.30);
  float hemi = 0.32 + 0.08 * (0.5 + 0.5 * n.z);
  float key  = 0.58 * max(dot(n, key_dir), 0.0);
  float fill = 0.22 * max(dot(n, fill_dir), 0.0);
  float rim  = 0.16 * pow(1.0 - max(dot(n, v), 0.0), 2.6);
  vec3 h = normalize(key_dir + v);
  float nh = max(dot(n, h), 0.0);
  float spec = 0.34 * pow(nh, 48.0) + 0.12 * pow(nh, 14.0);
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
    std::uint32_t selected_surface,
    double dihedral_deg) {
  ViewportVertexBuffers out;
  out.triangles.reserve(mesh.triangles.size() * 27);
  out.tri_ids.reserve(mesh.triangles.size() * 6);
  const bool has_open = !mesh.open_edges.empty();

  // Per-surface smooth vertex normals + feature edge extraction (GUI-4.1, GUI-4.3)
  struct EdgeAdj {
    std::uint32_t n0 = 0;
    std::uint32_t n1 = 0;
    std::uint32_t surf_a = 0;
    std::uint32_t surf_b = 0;
    Vec3 norm_a{};
    Vec3 norm_b{};
    int count = 0;
  };
  std::unordered_map<std::uint64_t, EdgeAdj> edge_map;
  edge_map.reserve(mesh.triangles.size() * 2);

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
      out.tri_ids.push_back(static_cast<float>(vid));
      out.tri_ids.push_back(static_cast<float>(sid));
    }

    const std::uint32_t verts[3] = {t[0], t[1], t[2]};
    for (int e = 0; e < 3; ++e) {
      const std::uint32_t u = verts[e];
      const std::uint32_t v = verts[(e + 1) % 3];
      auto& adj = edge_map[edge_key(u, v)];
      if (adj.count == 0) {
        adj.n0 = u;
        adj.n1 = v;
        adj.surf_a = sid;
        adj.norm_a = n;
        adj.count = 1;
      } else if (adj.count == 1) {
        adj.surf_b = sid;
        adj.norm_b = n;
        adj.count = 2;
      } else {
        ++adj.count;
      }
    }
  }

  // Extract CAD feature edges: surface-ID boundaries or sharp dihedral angles >= dihedral_deg (GUI-4.3)
  const double cos_thresh = std::cos(dihedral_deg * 3.14159265358979323846 / 180.0);
  const Rgb feat_col = active_tokens().mesh_edge_overlay;
  for (const auto& [_, adj] : edge_map) {
    const bool is_boundary = (adj.count == 1) || (adj.surf_a != adj.surf_b);
    const bool is_sharp = (adj.count >= 2) && (dot(adj.norm_a, adj.norm_b) < cos_thresh);
    if (is_boundary || is_sharp) {
      push_line_vert(out.feature_edges, mesh.nodes[adj.n0], feat_col);
      push_line_vert(out.feature_edges, mesh.nodes[adj.n1], feat_col);
    }
  }

  for (const auto& [p0, p1] : mesh.open_edges) {
    push_line_vert(out.open_edges, p0, Rgb{0.95f, 0.12f, 0.12f});
    push_line_vert(out.open_edges, p1, Rgb{0.95f, 0.12f, 0.12f});
  }
  return out;
}

void update_scene_colors_in_place(
    std::vector<float>& triangles,
    const std::vector<float>& tri_ids,
    bool has_open_edges,
    ColorByMode color_by,
    const std::map<std::uint32_t, std::string>& vol_materials,
    const std::map<std::uint32_t, std::string>& surf_bcs,
    const std::set<std::uint32_t>& selected_volumes,
    const std::set<std::uint32_t>& hidden_volumes,
    std::uint32_t hovered_volume,
    std::uint32_t selected_surface) {
  const std::size_t n_verts = tri_ids.size() / 2;
  if (triangles.size() < n_verts * 9) return;
  for (std::size_t v = 0; v < n_verts; ++v) {
    const std::uint32_t vid = static_cast<std::uint32_t>(tri_ids[v * 2]);
    const std::uint32_t sid = static_cast<std::uint32_t>(tri_ids[v * 2 + 1]);
    if (hidden_volumes.count(vid) != 0) {
      triangles[v * 9 + 6] = -1.0f;  // Discarded in fragment shader
      triangles[v * 9 + 7] = -1.0f;
      triangles[v * 9 + 8] = -1.0f;
      continue;
    }
    Rgb col = resolve_color(color_by, vid, sid, has_open_edges, vol_materials, surf_bcs);
    if (selected_surface != 0 && sid == selected_surface) {
      col = mix_rgb(col, Rgb{0.05f, 0.85f, 0.95f}, 0.65f);
    } else if (selected_volumes.count(vid) != 0) {
      col = mix_rgb(col, Rgb{0.98f, 0.78f, 0.18f}, 0.52f);
    } else if (hovered_volume != 0 && vid == hovered_volume) {
      col = mix_rgb(col, Rgb{1.0f, 1.0f, 1.0f}, 0.25f);
    }
    triangles[v * 9 + 6] = col.r;
    triangles[v * 9 + 7] = col.g;
    triangles[v * 9 + 8] = col.b;
  }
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
  for (int i = -steps / 2; i <= steps / 2; ++i) {
    const Rgb c = (i == 0) ? tok.grid_major : tok.grid_minor;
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

std::vector<float> build_clip_gizmo_quad(const BBox& bbox,
                                         int axis,
                                         float normalized_pos) {
  std::vector<float> out;
  if (bbox.empty() || axis <= 0 || axis > 3) return out;
  const Vec3 pad = (bbox.hi - bbox.lo) * 0.08;
  const Vec3 lo = bbox.lo - pad;
  const Vec3 hi = bbox.hi + pad;
  const Rgb c{0.15f, 0.58f, 0.92f};
  std::array<Vec3, 4> q;
  if (axis == 1) {
    const double x = bbox.lo.x + normalized_pos * (bbox.hi.x - bbox.lo.x);
    q = {{{x, lo.y, lo.z}, {x, hi.y, lo.z}, {x, hi.y, hi.z}, {x, lo.y, hi.z}}};
  } else if (axis == 2) {
    const double y = bbox.lo.y + normalized_pos * (bbox.hi.y - bbox.lo.y);
    q = {{{lo.x, y, lo.z}, {hi.x, y, lo.z}, {hi.x, y, hi.z}, {lo.x, y, hi.z}}};
  } else {
    const double z = bbox.lo.z + normalized_pos * (bbox.hi.z - bbox.lo.z);
    q = {{{lo.x, lo.y, z}, {hi.x, lo.y, z}, {hi.x, hi.y, z}, {lo.x, hi.y, z}}};
  }
  const int kPairs[4][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}};
  for (const auto& e : kPairs) {
    push_line_vert(out, q[e[0]], c);
    push_line_vert(out, q[e[1]], c);
  }
  return out;
}

Bvh build_mesh_bvh(const api::MeshBuffer& mesh) {
  Bvh bvh;
  if (mesh.triangles.empty()) return bvh;
  std::vector<BBox> boxes;
  boxes.reserve(mesh.triangles.size());
  for (const auto& t : mesh.triangles) {
    BBox b;
    b.expand(mesh.nodes[t[0]]);
    b.expand(mesh.nodes[t[1]]);
    b.expand(mesh.nodes[t[2]]);
    boxes.push_back(b);
  }
  bvh.build(boxes);
  return bvh;
}

PickResult pick_mesh_ray(const api::MeshBuffer& mesh,
                         const Vec3& ray_origin,
                         const Vec3& ray_dir,
                         const std::set<std::uint32_t>& hidden_volumes,
                         bool clip_enabled,
                         const std::array<double, 4>& clip_plane,
                         const Bvh* bvh) {
  PickResult best;
  double best_t = std::numeric_limits<double>::infinity();

  auto test_triangle = [&](std::size_t i) {
    const std::uint32_t vid =
        (i < mesh.tri_volume_ids.size()) ? mesh.tri_volume_ids[i] : 0;
    if (hidden_volumes.count(vid) != 0) return;

    const auto& tri = mesh.triangles[i];
    const Vec3& a = mesh.nodes[tri[0]];
    const Vec3& b = mesh.nodes[tri[1]];
    const Vec3& c = mesh.nodes[tri[2]];

    const Vec3 e1 = b - a;
    const Vec3 e2 = c - a;
    const Vec3 pvec = cross(ray_dir, e2);
    const double det = dot(e1, pvec);
    if (std::abs(det) < 1e-12) return;

    const double inv_det = 1.0 / det;
    const Vec3 tvec = ray_origin - a;
    const double u = dot(tvec, pvec) * inv_det;
    if (u < 0.0 || u > 1.0) return;

    const Vec3 qvec = cross(tvec, e1);
    const double v = dot(ray_dir, qvec) * inv_det;
    if (v < 0.0 || u + v > 1.0) return;

    const double t = dot(e2, qvec) * inv_det;
    if (t <= 1e-6 || t >= best_t) return;

    const Vec3 hit_pt = ray_origin + ray_dir * t;
    if (clip_enabled) {
      const double side = clip_plane[0] * hit_pt.x + clip_plane[1] * hit_pt.y +
                          clip_plane[2] * hit_pt.z + clip_plane[3];
      if (side < 0.0) return;
    }

    best_t = t;
    best.hit = true;
    best.volume_id = vid;
    best.surface_id = (i < mesh.tri_surface_ids.size()) ? mesh.tri_surface_ids[i] : 0;
    best.hit_point = hit_pt;
  };

  if (bvh && !bvh->empty()) {
    std::vector<std::uint32_t> candidates;
    bvh->query_ray(Ray{ray_origin, ray_dir}, 1e-6, 1e12, candidates);
    for (std::uint32_t idx : candidates) {
      if (idx < mesh.triangles.size()) test_triangle(idx);
    }
    return best;
  }

  for (std::size_t i = 0; i < mesh.triangles.size(); ++i) {
    test_triangle(i);
  }
  return best;
}

}  // namespace cad2dagmc::gui
