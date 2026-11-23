// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/viewport_scene.hpp"
#include "meshx/gui/viewport_widget.hpp"

#include <QVector3D>

#include <algorithm>
#include <array>
#include <cmath>

namespace meshx::gui {
namespace {

Rgb block_palette_color(std::size_t idx) {
  static constexpr std::array<Rgb, 10> kPalette = {{
      {0.34f, 0.65f, 0.94f}, {0.95f, 0.60f, 0.28f}, {0.36f, 0.80f, 0.55f},
      {0.91f, 0.43f, 0.49f}, {0.68f, 0.54f, 0.92f}, {0.93f, 0.80f, 0.34f},
      {0.28f, 0.82f, 0.84f}, {0.86f, 0.55f, 0.78f}, {0.56f, 0.78f, 0.38f},
      {0.48f, 0.62f, 0.90f},
  }};
  return kPalette[idx % kPalette.size()];
}

Rgb fem_sj_color(double sj) {
  const auto mix = [](Rgb a, Rgb b, float t) {
    return Rgb{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
  };
  if (sj <= 0.0) return Rgb{0.94f, 0.14f, 0.16f};
  const float t = std::clamp(static_cast<float>((0.5 - sj) / 0.5), 0.0f, 1.0f);
  const Rgb good{0.14f, 0.70f, 0.64f};
  const Rgb mid{0.96f, 0.78f, 0.18f};
  const Rgb bad{0.92f, 0.22f, 0.22f};
  return (t < 0.5f) ? mix(good, mid, t * 2.0f) : mix(mid, bad, (t - 0.5f) * 2.0f);
}

void push_vert(std::vector<float>& dst, const Vec3& p, const Vec3& n, const Rgb& c) {
  dst.push_back(static_cast<float>(p.x));
  dst.push_back(static_cast<float>(p.y));
  dst.push_back(static_cast<float>(p.z));
  dst.push_back(static_cast<float>(n.x));
  dst.push_back(static_cast<float>(n.y));
  dst.push_back(static_cast<float>(n.z));
  dst.push_back(c.r);
  dst.push_back(c.g);
  dst.push_back(c.b);
}

}  // namespace

TetSliceBuffers build_tet_slice_buffers(const api::MeshBuffer& mesh,
                                          const std::array<double, 4>& clip_plane,
                                          bool color_by_quality,
                                          const std::set<std::uint32_t>& hidden_volumes) {
  TetSliceBuffers out;
  if (mesh.tets.empty() || mesh.nodes.empty()) return out;

  const Vec3 pn = normalized(Vec3{clip_plane[0], clip_plane[1], clip_plane[2]});
  const Rgb cut_edge_col{0.12f, 0.14f, 0.18f};

  static constexpr std::array<std::pair<int, int>, 6> kEdges{{
      {0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3},
  }};

  for (std::size_t ti = 0; ti < mesh.tets.size(); ++ti) {
    const std::uint32_t bid = (ti < mesh.tet_block_ids.size()) ? mesh.tet_block_ids[ti] : 1;
    if (hidden_volumes.count(bid) != 0) continue;

    const auto& t = mesh.tets[ti];
    if (t[0] >= mesh.nodes.size() || t[1] >= mesh.nodes.size() ||
        t[2] >= mesh.nodes.size() || t[3] >= mesh.nodes.size()) {
      continue;
    }
    const Vec3 p[4]{mesh.nodes[t[0]], mesh.nodes[t[1]], mesh.nodes[t[2]], mesh.nodes[t[3]]};
    double d[4]{};
    double dmin = 1e30, dmax = -1e30;
    for (int k = 0; k < 4; ++k) {
      d[k] = clip_plane[0] * p[k].x + clip_plane[1] * p[k].y +
             clip_plane[2] * p[k].z + clip_plane[3];
      dmin = std::min(dmin, d[k]);
      dmax = std::max(dmax, d[k]);
    }
    if (dmin > 0.0 || dmax < 0.0) continue;

    std::vector<Vec3> pts;
    pts.reserve(4);
    for (const auto& [ea, eb] : kEdges) {
      const bool pos_a = (d[ea] >= 0.0);
      const bool pos_b = (d[eb] >= 0.0);
      if (pos_a == pos_b) continue;
      const double denom = d[ea] - d[eb];
      const double alpha = (std::abs(denom) > 1e-18) ? (d[ea] / denom) : 0.5;
      pts.push_back(p[ea] + (p[eb] - p[ea]) * std::clamp(alpha, 0.0, 1.0));
    }
    if (pts.size() < 3) continue;

    if (pts.size() == 4) {
      Vec3 center{};
      for (const auto& q : pts) center = center + q;
      center = center * 0.25;
      const Vec3 ref_u = normalized(pts[0] - center);
      const Vec3 ref_v = cross(pn, ref_u);
      std::sort(pts.begin(), pts.end(), [&](const Vec3& lhs, const Vec3& rhs) {
        const double al = std::atan2(dot(lhs - center, ref_v), dot(lhs - center, ref_u));
        const double ar = std::atan2(dot(rhs - center, ref_v), dot(rhs - center, ref_u));
        return al < ar;
      });
    }

    const Rgb col = (color_by_quality && ti < mesh.tet_scaled_jacobians.size())
                        ? fem_sj_color(mesh.tet_scaled_jacobians[ti])
                        : block_palette_color(bid);

    push_vert(out.tris, pts[0], pn, col);
    push_vert(out.tris, pts[1], pn, col);
    push_vert(out.tris, pts[2], pn, col);
    if (pts.size() == 4) {
      push_vert(out.tris, pts[0], pn, col);
      push_vert(out.tris, pts[2], pn, col);
      push_vert(out.tris, pts[3], pn, col);
    }

    for (std::size_t k = 0; k < pts.size(); ++k) {
      push_vert(out.edges, pts[k], pn, cut_edge_col);
      push_vert(out.edges, pts[(k + 1) % pts.size()], pn, cut_edge_col);
    }
  }
  return out;
}

void ViewportWidget::setup_tet_slice_gl() {
  auto setup = [&](GLuint& vao, GLuint& vbo) {
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    const GLsizei stride = 9 * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(6 * sizeof(float)));
    glBindVertexArray(0);
  };
  setup(tet_slice_tri_vao_, tet_slice_tri_vbo_);
  setup(tet_slice_edge_vao_, tet_slice_edge_vbo_);
}

void ViewportWidget::destroy_tet_slice_gl() {
  for (GLuint* b : {&tet_slice_tri_vbo_, &tet_slice_edge_vbo_}) {
    if (*b) glDeleteBuffers(1, b);
  }
  for (GLuint* a : {&tet_slice_tri_vao_, &tet_slice_edge_vao_}) {
    if (*a) glDeleteVertexArrays(1, a);
  }
}

void ViewportWidget::rebuild_and_upload_tet_slice() {
  if (!tet_slice_dirty_) return;
  tet_slice_dirty_ = false;
  if (clip_axis_ == ClipAxis::None || cached_mesh_.tets.empty()) {
    tet_slice_tri_data_.clear();
    tet_slice_edge_data_.clear();
    return;
  }
  const bool by_qual = (color_by_ == ColorByMode::QualityHeatmap ||
                        color_by_ == ColorByMode::FemQuality);
  auto sb = build_tet_slice_buffers(cached_mesh_, active_clip_plane(), by_qual, hidden_volumes_);
  tet_slice_tri_data_ = std::move(sb.tris);
  tet_slice_edge_data_ = std::move(sb.edges);
  glBindBuffer(GL_ARRAY_BUFFER, tet_slice_tri_vbo_);
  glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(tet_slice_tri_data_.size() * sizeof(float)),
               tet_slice_tri_data_.data(), GL_DYNAMIC_DRAW);
  glBindBuffer(GL_ARRAY_BUFFER, tet_slice_edge_vbo_);
  glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(tet_slice_edge_data_.size() * sizeof(float)),
               tet_slice_edge_data_.data(), GL_DYNAMIC_DRAW);
}

void ViewportWidget::draw_tet_slice() {
  if (clip_axis_ == ClipAxis::None || tet_slice_tri_data_.empty()) return;
  shader_->setUniformValue("u_clip_enabled", 0);
  shader_->setUniformValue("u_unlit", 0);
  shader_->setUniformValue("u_alpha", 1.0f);
  glBindVertexArray(tet_slice_tri_vao_);
  glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(tet_slice_tri_data_.size() / 9));
  glBindVertexArray(0);
  if (!tet_slice_edge_data_.empty()) {
    shader_->setUniformValue("u_unlit", 1);
    glLineWidth(1.2f);
    glBindVertexArray(tet_slice_edge_vao_);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(tet_slice_edge_data_.size() / 9));
    glBindVertexArray(0);
  }
}

}  // namespace meshx::gui
