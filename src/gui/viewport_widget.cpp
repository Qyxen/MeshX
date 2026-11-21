// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/viewport_widget.hpp"

#include <QKeyEvent>
#include <QMatrix4x4>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QVector3D>
#include <QVector4D>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include "cad2dagmc/gui/viewport_hud.hpp"
#include "cad2dagmc/gui/viewport_overlay.hpp"

namespace cad2dagmc::gui {

ViewportWidget::ViewportWidget(QWidget* parent) : QOpenGLWidget(parent) {
  setMinimumSize(400, 300);
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  setAutoFillBackground(false);

  hud_ = new ViewportHud(this);
  connect(hud_, &ViewportHud::render_mode_changed, this, [this](int idx) {
    set_render_mode(static_cast<RenderMode>(idx));
  });
  connect(hud_, &ViewportHud::color_by_changed, this, [this](int idx) {
    set_color_by(static_cast<ColorByMode>(idx));
  });
  connect(hud_, &ViewportHud::clip_changed, this, [this](int axis, float pos) {
    set_clip_plane(static_cast<ClipAxis>(axis), pos);
    layout_hud();
  });
  connect(hud_, &ViewportHud::grid_toggled, this, &ViewportWidget::set_show_grid);
  connect(hud_, &ViewportHud::ortho_toggled, this, &ViewportWidget::set_orthographic);
}

ViewportWidget::~ViewportWidget() {
  makeCurrent();
  if (bg_vao_) glDeleteVertexArrays(1, &bg_vao_);
  if (tri_vbo_) glDeleteBuffers(1, &tri_vbo_);
  if (tri_vao_) glDeleteVertexArrays(1, &tri_vao_);
  if (edge_vbo_) glDeleteBuffers(1, &edge_vbo_);
  if (edge_vao_) glDeleteVertexArrays(1, &edge_vao_);
  if (grid_vbo_) glDeleteBuffers(1, &grid_vbo_);
  if (grid_vao_) glDeleteVertexArrays(1, &grid_vao_);
  if (graveyard_vbo_) glDeleteBuffers(1, &graveyard_vbo_);
  if (graveyard_vao_) glDeleteVertexArrays(1, &graveyard_vao_);
  doneCurrent();
}

void ViewportWidget::layout_hud() {
  if (!hud_) return;
  hud_->adjustSize();
  hud_->move(std::max(10, (width() - hud_->width()) / 2), 10);
}

void ViewportWidget::resizeEvent(QResizeEvent* event) {
  QOpenGLWidget::resizeEvent(event);
  layout_hud();
}

void ViewportWidget::set_mesh(const api::MeshBuffer& mesh) {
  cached_mesh_ = mesh;
  rebuild_mesh_vertices();
  fit_view();
  update();
}

void ViewportWidget::set_scene(const api::MeshBuffer& mesh,
                               const std::vector<api::VolumeSummary>& volumes,
                               const std::vector<api::SurfaceSummary>& surfaces) {
  cached_mesh_ = mesh;
  vol_materials_.clear();
  for (const auto& v : volumes) vol_materials_[v.id] = v.material;
  surf_bcs_.clear();
  for (const auto& s : surfaces) {
    if (!s.bc.empty()) surf_bcs_[s.id] = s.bc;
  }
  num_volumes_ = volumes.size();
  num_surfaces_ = surfaces.size();
  rebuild_mesh_vertices();
  fit_view();
  update();
}

void ViewportWidget::rebuild_mesh_vertices() {
  auto bufs = build_scene_buffers(cached_mesh_, color_by_, vol_materials_, surf_bcs_,
                                  selected_volumes_, hidden_volumes_, hovered_volume_);
  tri_vertex_data_ = std::move(bufs.triangles);
  edge_vertex_data_ = std::move(bufs.open_edges);
  mesh_bbox_ = bufs.bbox;
  buffers_dirty_ = true;
  grid_dirty_ = true;
  graveyard_dirty_ = true;
}

void ViewportWidget::set_selected_volumes(const std::set<std::uint32_t>& vols) {
  if (selected_volumes_ == vols) return;
  selected_volumes_ = vols;
  rebuild_mesh_vertices();
  update();
}

void ViewportWidget::set_hidden_volumes(const std::set<std::uint32_t>& vols) {
  if (hidden_volumes_ == vols) return;
  hidden_volumes_ = vols;
  rebuild_mesh_vertices();
  update();
}

void ViewportWidget::hide_selected() {
  if (selected_volumes_.empty()) return;
  for (std::uint32_t id : selected_volumes_) hidden_volumes_.insert(id);
  selected_volumes_.clear();
  rebuild_mesh_vertices();
  update();
  emit visibility_changed(hidden_volumes_);
  emit selection_changed(selected_volumes_);
}

void ViewportWidget::isolate_selected() {
  if (selected_volumes_.empty()) return;
  hidden_volumes_.clear();
  for (const auto& [vid, _] : vol_materials_) {
    if (selected_volumes_.count(vid) == 0) hidden_volumes_.insert(vid);
  }
  rebuild_mesh_vertices();
  update();
  emit visibility_changed(hidden_volumes_);
}

void ViewportWidget::show_all_volumes() {
  if (hidden_volumes_.empty()) return;
  hidden_volumes_.clear();
  rebuild_mesh_vertices();
  update();
  emit visibility_changed(hidden_volumes_);
}

void ViewportWidget::zoom_to_selection() {
  if (selected_volumes_.empty()) {
    fit_view();
    return;
  }
  BBox box;
  for (std::size_t i = 0; i < cached_mesh_.triangles.size(); ++i) {
    const std::uint32_t vid =
        (i < cached_mesh_.tri_volume_ids.size()) ? cached_mesh_.tri_volume_ids[i] : 0;
    if (selected_volumes_.count(vid) == 0) continue;
    const auto& t = cached_mesh_.triangles[i];
    box.expand(cached_mesh_.nodes[t[0]]);
    box.expand(cached_mesh_.nodes[t[1]]);
    box.expand(cached_mesh_.nodes[t[2]]);
  }
  camera_.fit_bbox(box.empty() ? mesh_bbox_ : box);
  update();
}

void ViewportWidget::fit_view() {
  camera_.fit_bbox(mesh_bbox_);
  update();
}

void ViewportWidget::focus_point(const Vec3& pt) {
  const float r = mesh_bbox_.empty() ? 5.0f : static_cast<float>(mesh_bbox_.diagonal() * 0.2);
  camera_.focus_point(pt, r);
  update();
}

void ViewportWidget::set_render_mode(RenderMode mode) {
  render_mode_ = mode;
  hud_->set_render_index(static_cast<int>(mode));
  update();
}

void ViewportWidget::set_color_by(ColorByMode mode) {
  color_by_ = mode;
  hud_->set_color_by_index(static_cast<int>(mode));
  rebuild_mesh_vertices();
  update();
}

void ViewportWidget::set_clip_plane(ClipAxis axis, float normalized_pos) {
  clip_axis_ = axis;
  clip_pos_ = std::clamp(normalized_pos, 0.0f, 1.0f);
  hud_->set_clip_state(static_cast<int>(axis), static_cast<int>(clip_pos_ * 100.0f));
  layout_hud();
  update();
}

void ViewportWidget::set_show_grid(bool show) {
  show_grid_ = show;
  hud_->set_grid_checked(show);
  update();
}

void ViewportWidget::set_graveyard_preview(bool enabled,
                                           double margin_fraction,
                                           double thickness) {
  show_graveyard_ = enabled;
  graveyard_margin_ = margin_fraction;
  graveyard_thickness_ = thickness;
  graveyard_dirty_ = true;
  update();
}

void ViewportWidget::set_orthographic(bool ortho) {
  camera_.set_orthographic(ortho);
  hud_->set_ortho_checked(ortho);
  update();
}

void ViewportWidget::set_wireframe(bool enabled) {
  set_render_mode(enabled ? RenderMode::Wireframe : RenderMode::ShadedEdges);
}

void ViewportWidget::set_xray(bool enabled) {
  set_render_mode(enabled ? RenderMode::XRay : RenderMode::ShadedEdges);
}

void ViewportWidget::set_dark_theme(bool dark) {
  dark_theme_ = dark;
  grid_dirty_ = true;
  if (hud_) hud_->set_dark_theme(dark);
  update();
}

void ViewportWidget::set_standard_view(float yaw_deg, float pitch_deg) {
  camera_.set_standard_view(yaw_deg, pitch_deg);
  update();
}

void ViewportWidget::initializeGL() {
  initializeOpenGLFunctions();
  glGenVertexArrays(1, &bg_vao_);

  bg_shader_ = std::make_unique<QOpenGLShaderProgram>();
  bg_shader_->addShaderFromSourceCode(QOpenGLShader::Vertex, backdrop_vertex_shader());
  bg_shader_->addShaderFromSourceCode(QOpenGLShader::Fragment, backdrop_fragment_shader());
  bg_shader_->link();

  shader_ = std::make_unique<QOpenGLShaderProgram>();
  shader_->addShaderFromSourceCode(QOpenGLShader::Vertex, scene_vertex_shader());
  shader_->addShaderFromSourceCode(QOpenGLShader::Fragment, scene_fragment_shader());
  shader_->link();

  auto setup_vao = [&](GLuint& vao, GLuint& vbo) {
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    const GLsizei stride = 9 * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride,
                          reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride,
                          reinterpret_cast<void*>(6 * sizeof(float)));
    glBindVertexArray(0);
  };
  setup_vao(tri_vao_, tri_vbo_);
  setup_vao(edge_vao_, edge_vbo_);
  setup_vao(grid_vao_, grid_vbo_);
  setup_vao(graveyard_vao_, graveyard_vbo_);
}

void ViewportWidget::upload_buffers() {
  if (buffers_dirty_) {
    buffers_dirty_ = false;
    glBindBuffer(GL_ARRAY_BUFFER, tri_vbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(tri_vertex_data_.size() * sizeof(float)),
                 tri_vertex_data_.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, edge_vbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(edge_vertex_data_.size() * sizeof(float)),
                 edge_vertex_data_.data(), GL_STATIC_DRAW);
  }
  if (grid_dirty_) {
    grid_dirty_ = false;
    grid_vertex_data_ = build_ground_grid(mesh_bbox_, dark_theme_);
    glBindBuffer(GL_ARRAY_BUFFER, grid_vbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(grid_vertex_data_.size() * sizeof(float)),
                 grid_vertex_data_.data(), GL_STATIC_DRAW);
  }
  if (graveyard_dirty_) {
    graveyard_dirty_ = false;
    graveyard_vertex_data_ =
        build_graveyard_wireframe(mesh_bbox_, graveyard_margin_, graveyard_thickness_);
    glBindBuffer(GL_ARRAY_BUFFER, graveyard_vbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(graveyard_vertex_data_.size() * sizeof(float)),
                 graveyard_vertex_data_.data(), GL_STATIC_DRAW);
  }
}

void ViewportWidget::resizeGL(int w, int h) {
  glViewport(0, 0, w, h);
}

void ViewportWidget::paintGL() {
  upload_buffers();
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

  // 1. Studio gradient backdrop
  if (bg_shader_ && bg_shader_->isLinked()) {
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    bg_shader_->bind();
    bg_shader_->setUniformValue("u_bottom",
                                dark_theme_ ? QVector3D(0.086f, 0.098f, 0.118f)
                                            : QVector3D(0.902f, 0.925f, 0.957f));
    bg_shader_->setUniformValue("u_top",
                                dark_theme_ ? QVector3D(0.129f, 0.153f, 0.200f)
                                            : QVector3D(0.969f, 0.976f, 0.988f));
    glBindVertexArray(bg_vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    bg_shader_->release();
    glDepthMask(GL_TRUE);
  }

  const float aspect = (height() > 0) ? (static_cast<float>(width()) / height()) : 1.0f;
  const auto proj = camera_.projection_matrix(aspect);
  const auto view = camera_.view_matrix();
  const Vec3 eye = camera_.eye_position();

  QMatrix4x4 m_proj;
  QMatrix4x4 m_view;
  for (int c = 0; c < 4; ++c) {
    for (int r = 0; r < 4; ++r) {
      m_proj(r, c) = proj[c * 4 + r];
      m_view(r, c) = view[c * 4 + r];
    }
  }

  // 2. 3D scene
  if (shader_ && shader_->isLinked()) {
    glEnable(GL_DEPTH_TEST);
    shader_->bind();
    shader_->setUniformValue("u_mvp", m_proj * m_view);
    shader_->setUniformValue("u_eye", QVector3D(static_cast<float>(eye.x),
                                                static_cast<float>(eye.y),
                                                static_cast<float>(eye.z)));
    shader_->setUniformValue("u_use_override", 0);

    if (show_grid_ && !grid_vertex_data_.empty()) {
      shader_->setUniformValue("u_clip_enabled", 0);
      shader_->setUniformValue("u_unlit", 1);
      shader_->setUniformValue("u_alpha", 1.0f);
      glLineWidth(1.0f);
      glBindVertexArray(grid_vao_);
      glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(grid_vertex_data_.size() / 9));
      glBindVertexArray(0);
    }

    const bool clip_on = (clip_axis_ != ClipAxis::None && !mesh_bbox_.empty());
    if (clip_on) {
      glEnable(GL_CLIP_DISTANCE0);
      const auto p = active_clip_plane();
      shader_->setUniformValue("u_clip_enabled", 1);
      shader_->setUniformValue(
          "u_clip_plane",
          QVector4D(static_cast<float>(p[0]), static_cast<float>(p[1]),
                    static_cast<float>(p[2]), static_cast<float>(p[3])));
    } else {
      shader_->setUniformValue("u_clip_enabled", 0);
    }

    if (!tri_vertex_data_.empty()) {
      const GLsizei tri_verts = static_cast<GLsizei>(tri_vertex_data_.size() / 9);
      glBindVertexArray(tri_vao_);
      const bool xray = (render_mode_ == RenderMode::XRay);
      const bool wire = (render_mode_ == RenderMode::Wireframe);
      if (xray) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
      }
      if (render_mode_ == RenderMode::ShadedEdges) {
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.0f, 1.0f);
      }
      glPolygonMode(GL_FRONT_AND_BACK, wire ? GL_LINE : GL_FILL);
      shader_->setUniformValue("u_alpha", xray ? 0.32f : 1.0f);
      shader_->setUniformValue("u_unlit", 0);
      glDrawArrays(GL_TRIANGLES, 0, tri_verts);

      if (render_mode_ == RenderMode::ShadedEdges) {
        glDisable(GL_POLYGON_OFFSET_FILL);
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        glLineWidth(1.0f);
        shader_->setUniformValue("u_use_override", 1);
        shader_->setUniformValue("u_override_col",
                                 dark_theme_ ? QVector3D(0.10f, 0.12f, 0.16f)
                                             : QVector3D(0.18f, 0.22f, 0.28f));
        shader_->setUniformValue("u_alpha", 0.75f);
        glDrawArrays(GL_TRIANGLES, 0, tri_verts);
        shader_->setUniformValue("u_use_override", 0);
      }
      glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
      if (xray) {
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
      }
      glBindVertexArray(0);
    }

    if (!edge_vertex_data_.empty()) {
      glBindVertexArray(edge_vao_);
      glLineWidth(2.5f);
      shader_->setUniformValue("u_alpha", 1.0f);
      shader_->setUniformValue("u_unlit", 1);
      glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(edge_vertex_data_.size() / 9));
      glBindVertexArray(0);
    }

    if (show_graveyard_ && !graveyard_vertex_data_.empty()) {
      glBindVertexArray(graveyard_vao_);
      glLineWidth(1.8f);
      shader_->setUniformValue("u_clip_enabled", 0);
      shader_->setUniformValue("u_alpha", 1.0f);
      shader_->setUniformValue("u_unlit", 1);
      glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(graveyard_vertex_data_.size() / 9));
      glBindVertexArray(0);
    }

    if (clip_on) glDisable(GL_CLIP_DISTANCE0);
    shader_->release();
    glDisable(GL_DEPTH_TEST);
  }

  // 3. 2D Overlays (XYZ Triad, View Cube, Stats Pill)
  OverlayStats stats;
  stats.volumes = num_volumes_;
  stats.surfaces = num_surfaces_;
  stats.triangles = cached_mesh_.triangles.size();
  stats.open_edges = cached_mesh_.open_edges.size();
  stats.orthographic = camera_.is_orthographic();
  stats.dark_theme = dark_theme_;

  QPainter painter(this);
  paint_viewport_overlays(painter, size(), view, stats);
}

}  // namespace cad2dagmc::gui
