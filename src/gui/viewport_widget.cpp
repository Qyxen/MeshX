// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/viewport_widget.hpp"

#include <QFileDialog>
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

#include "cad2dagmc/gui/design_tokens.hpp"
#include "cad2dagmc/gui/viewport_hud.hpp"
#include "cad2dagmc/gui/viewport_overlay.hpp"

namespace cad2dagmc::gui {

ViewportWidget::ViewportWidget(QWidget* parent) : QOpenGLWidget(parent) {
  setMinimumSize(260, 200);
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  setAutoFillBackground(false);
  hover_timer_.start();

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
  connect(hud_, &ViewportHud::clip_flipped, this, &ViewportWidget::flip_clip_plane);
  connect(hud_, &ViewportHud::grid_toggled, this, &ViewportWidget::set_show_grid);
  connect(hud_, &ViewportHud::ortho_toggled, this, &ViewportWidget::set_orthographic);

  welcome_overlay_ = new WelcomeOverlay(this);
  connect(welcome_overlay_, &WelcomeOverlay::import_clicked, this,
          &ViewportWidget::import_requested);
  connect(welcome_overlay_, &WelcomeOverlay::open_project_clicked, this,
          &ViewportWidget::open_project_requested);
  connect(welcome_overlay_, &WelcomeOverlay::recent_file_clicked, this,
          &ViewportWidget::recent_file_requested);
}

ViewportWidget::~ViewportWidget() {
  makeCurrent();
  if (bg_vao_) glDeleteVertexArrays(1, &bg_vao_);
  for (GLuint* b : {&tri_vbo_, &feat_edge_vbo_, &edge_vbo_, &grid_vbo_,
                    &graveyard_vbo_, &clip_gizmo_vbo_}) {
    if (*b) glDeleteBuffers(1, b);
  }
  for (GLuint* a : {&tri_vao_, &feat_edge_vao_, &edge_vao_, &grid_vao_,
                    &graveyard_vao_, &clip_gizmo_vao_}) {
    if (*a) glDeleteVertexArrays(1, a);
  }
  doneCurrent();
}

void ViewportWidget::layout_hud() {
  if (hud_) {
    hud_->adjustSize();
    hud_->move(std::max(10, (width() - hud_->width()) / 2), 10);
  }
  if (welcome_overlay_) {
    welcome_overlay_->adjustSize();
    welcome_overlay_->move((width() - welcome_overlay_->width()) / 2,
                           (height() - welcome_overlay_->height()) / 2);
    welcome_overlay_->setVisible(cached_mesh_.triangles.empty());
  }
}

void ViewportWidget::resizeEvent(QResizeEvent* event) {
  QOpenGLWidget::resizeEvent(event);
  layout_hud();
}

void ViewportWidget::set_mesh(const api::MeshBuffer& mesh) {
  cached_mesh_ = mesh;
  mesh_bvh_ = build_mesh_bvh(cached_mesh_);
  rebuild_mesh_vertices();
  layout_hud();
  fit_view();
  update();
}

void ViewportWidget::set_scene(const api::MeshBuffer& mesh,
                               const std::vector<api::VolumeSummary>& volumes,
                               const std::vector<api::SurfaceSummary>& surfaces,
                               bool fit_camera) {
  const bool was_empty = cached_mesh_.triangles.empty();
  cached_mesh_ = mesh;
  mesh_bvh_ = build_mesh_bvh(cached_mesh_);
  vol_materials_.clear();
  vol_names_.clear();
  vol_volumes_.clear();
  for (const auto& v : volumes) {
    vol_materials_[v.id] = v.material;
    vol_names_[v.id] = v.name;
    vol_volumes_[v.id] = v.volume;
  }
  surf_bcs_.clear();
  for (const auto& s : surfaces) {
    if (!s.bc.empty()) surf_bcs_[s.id] = s.bc;
  }
  num_volumes_ = volumes.size();
  num_surfaces_ = surfaces.size();
  rebuild_mesh_vertices();
  layout_hud();
  if (fit_camera || was_empty) fit_view();
  update();
}

void ViewportWidget::update_attributes(const std::vector<api::VolumeSummary>& volumes,
                                       const std::vector<api::SurfaceSummary>& surfaces) {
  vol_materials_.clear();
  vol_names_.clear();
  vol_volumes_.clear();
  for (const auto& v : volumes) {
    vol_materials_[v.id] = v.material;
    vol_names_[v.id] = v.name;
    vol_volumes_[v.id] = v.volume;
  }
  surf_bcs_.clear();
  for (const auto& s : surfaces) {
    if (!s.bc.empty()) surf_bcs_[s.id] = s.bc;
  }
  num_volumes_ = volumes.size();
  num_surfaces_ = surfaces.size();
  recolor_mesh_vertices();
  update();
}

void ViewportWidget::rebuild_mesh_vertices() {
  ++geometry_rebuild_count_;
  // Build full geometry with empty hidden_volumes so visibility/selection/hover/color-by
  // can update in-place via recolor_mesh_vertices() without rebuilding geometry (GUI-4.1 / R1).
  auto bufs = build_scene_buffers(cached_mesh_, color_by_, vol_materials_, surf_bcs_,
                                  selected_volumes_, {}, hovered_volume_,
                                  selected_surface_);
  tri_vertex_data_ = std::move(bufs.triangles);
  tri_id_data_ = std::move(bufs.tri_ids);
  tri_quality_data_ = std::move(bufs.tri_quality);
  feat_edge_vertex_data_ = std::move(bufs.feature_edges);
  edge_vertex_data_ = std::move(bufs.open_edges);
  mesh_bbox_ = bufs.bbox;
  if (!hidden_volumes_.empty()) {
    update_scene_colors_in_place(tri_vertex_data_, tri_id_data_, tri_quality_data_,
                                 cached_mesh_.issue_volume_ids, cached_mesh_.overlap_volume_ids,
                                 color_by_, vol_materials_, surf_bcs_, selected_volumes_,
                                 hidden_volumes_, hovered_volume_, selected_surface_);
  }
  buffers_dirty_ = true; colors_dirty_ = false; grid_dirty_ = true;
  graveyard_dirty_ = true; clip_gizmo_dirty_ = true;
}

void ViewportWidget::recolor_mesh_vertices() {
  if (tri_vertex_data_.empty() || tri_id_data_.empty()) { rebuild_mesh_vertices(); return; }
  ++color_update_count_;
  update_scene_colors_in_place(tri_vertex_data_, tri_id_data_, tri_quality_data_,
                               cached_mesh_.issue_volume_ids, cached_mesh_.overlap_volume_ids,
                               color_by_, vol_materials_, surf_bcs_, selected_volumes_,
                               hidden_volumes_, hovered_volume_, selected_surface_);
  colors_dirty_ = true;
}

void ViewportWidget::fit_view() { camera_.fit_bbox(mesh_bbox_); update(); }

void ViewportWidget::focus_point(const Vec3& pt) {
  const float r = mesh_bbox_.empty() ? 5.0f : static_cast<float>(mesh_bbox_.diagonal() * 0.2);
  camera_.focus_point(pt, r);
  update();
}

void ViewportWidget::set_render_mode(RenderMode mode) { render_mode_ = mode; hud_->set_render_index(static_cast<int>(mode)); update(); }
void ViewportWidget::set_color_by(ColorByMode mode) { color_by_ = mode; hud_->set_color_by_index(static_cast<int>(mode)); recolor_mesh_vertices(); update(); }

double ViewportWidget::active_clip_world_coord() const {
  if (mesh_bbox_.empty()) return 0.0;
  if (clip_axis_ == ClipAxis::X) return mesh_bbox_.lo.x + clip_pos_ * (mesh_bbox_.hi.x - mesh_bbox_.lo.x);
  if (clip_axis_ == ClipAxis::Y) return mesh_bbox_.lo.y + clip_pos_ * (mesh_bbox_.hi.y - mesh_bbox_.lo.y);
  if (clip_axis_ == ClipAxis::Z) return mesh_bbox_.lo.z + clip_pos_ * (mesh_bbox_.hi.z - mesh_bbox_.lo.z);
  if (clip_axis_ == ClipAxis::View) return (clip_pos_ - 0.5) * mesh_bbox_.diagonal();
  return 0.0;
}

void ViewportWidget::set_clip_plane(ClipAxis axis, float normalized_pos) {
  clip_axis_ = axis;
  clip_pos_ = std::clamp(normalized_pos, 0.0f, 1.0f);
  clip_gizmo_dirty_ = true;
  hud_->set_clip_state(static_cast<int>(axis), static_cast<int>(std::lround(clip_pos_ * 1000.0f)),
                       active_clip_world_coord());
  layout_hud();
  update();
}

void ViewportWidget::flip_clip_plane() { clip_flipped_ = !clip_flipped_; update(); }
void ViewportWidget::set_show_grid(bool show) { show_grid_ = show; hud_->set_grid_checked(show); update(); }

void ViewportWidget::set_graveyard_preview(bool enabled, double margin_fraction, double thickness) {
  show_graveyard_ = enabled; graveyard_margin_ = margin_fraction; graveyard_thickness_ = thickness;
  graveyard_dirty_ = true; update();
}

void ViewportWidget::set_orthographic(bool ortho) { camera_.set_orthographic(ortho); hud_->set_ortho_checked(ortho); update(); }
void ViewportWidget::set_wireframe(bool enabled) { set_render_mode(enabled ? RenderMode::Wireframe : RenderMode::ShadedEdges); }
void ViewportWidget::set_xray(bool enabled) { set_render_mode(enabled ? RenderMode::XRay : RenderMode::ShadedEdges); }

void ViewportWidget::set_dark_theme(bool dark) {
  dark_theme_ = dark; grid_dirty_ = true;
  if (hud_) hud_->set_dark_theme(dark);
  if (left_tb_) left_tb_->set_dark_theme(dark);
  if (welcome_overlay_) welcome_overlay_->set_dark_theme(dark);
  update();
}

void ViewportWidget::set_standard_view(float yaw_deg, float pitch_deg) { camera_.set_standard_view(yaw_deg, pitch_deg); update(); }
bool ViewportWidget::save_screenshot(const QString& png_path) { return grab().save(png_path, "PNG"); }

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
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(6 * sizeof(float)));
    glBindVertexArray(0);
  };
  setup_vao(tri_vao_, tri_vbo_);
  setup_vao(feat_edge_vao_, feat_edge_vbo_);
  setup_vao(edge_vao_, edge_vbo_);
  setup_vao(grid_vao_, grid_vbo_);
  setup_vao(graveyard_vao_, graveyard_vbo_);
  setup_vao(clip_gizmo_vao_, clip_gizmo_vbo_);
}

void ViewportWidget::upload_buffers() {
  if (buffers_dirty_) {
    buffers_dirty_ = false;
    colors_dirty_ = false;
    glBindBuffer(GL_ARRAY_BUFFER, tri_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(tri_vertex_data_.size() * sizeof(float)),
                 tri_vertex_data_.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, feat_edge_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(feat_edge_vertex_data_.size() * sizeof(float)),
                 feat_edge_vertex_data_.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, edge_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(edge_vertex_data_.size() * sizeof(float)),
                 edge_vertex_data_.data(), GL_STATIC_DRAW);
  } else if (colors_dirty_) {
    colors_dirty_ = false;
    glBindBuffer(GL_ARRAY_BUFFER, tri_vbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0,
                    static_cast<GLsizeiptr>(tri_vertex_data_.size() * sizeof(float)),
                    tri_vertex_data_.data());
  }
  if (grid_dirty_) {
    grid_dirty_ = false;
    grid_vertex_data_ = build_ground_grid(mesh_bbox_, dark_theme_);
    glBindBuffer(GL_ARRAY_BUFFER, grid_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(grid_vertex_data_.size() * sizeof(float)),
                 grid_vertex_data_.data(), GL_STATIC_DRAW);
  }
  if (graveyard_dirty_) {
    graveyard_dirty_ = false;
    graveyard_vertex_data_ = build_graveyard_wireframe(mesh_bbox_, graveyard_margin_, graveyard_thickness_);
    glBindBuffer(GL_ARRAY_BUFFER, graveyard_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(graveyard_vertex_data_.size() * sizeof(float)),
                 graveyard_vertex_data_.data(), GL_STATIC_DRAW);
  }
  if (clip_gizmo_dirty_) {
    clip_gizmo_dirty_ = false;
    clip_gizmo_vertex_data_ = build_clip_gizmo_quad(mesh_bbox_, static_cast<int>(clip_axis_), clip_pos_);
    glBindBuffer(GL_ARRAY_BUFFER, clip_gizmo_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(clip_gizmo_vertex_data_.size() * sizeof(float)),
                 clip_gizmo_vertex_data_.data(), GL_STATIC_DRAW);
  }
}

void ViewportWidget::resizeGL(int w, int h) { glViewport(0, 0, w, h); }

void ViewportWidget::paintGL() {
  upload_buffers();
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

  const Tokens& tok = tokens_for(dark_theme_ ? ThemeMode::Dark : ThemeMode::Light);
  if (bg_shader_ && bg_shader_->isLinked()) {
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    bg_shader_->bind();
    bg_shader_->setUniformValue("u_bottom", QVector3D(tok.viewport_bottom.r, tok.viewport_bottom.g, tok.viewport_bottom.b));
    bg_shader_->setUniformValue("u_top", QVector3D(tok.viewport_top.r, tok.viewport_top.g, tok.viewport_top.b));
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

  if (shader_ && shader_->isLinked()) {
    glEnable(GL_DEPTH_TEST);
    shader_->bind();
    shader_->setUniformValue("u_mvp", m_proj * m_view);
    shader_->setUniformValue("u_eye", QVector3D(static_cast<float>(eye.x), static_cast<float>(eye.y), static_cast<float>(eye.z)));
    const QVector3D cam_r(m_view(0, 0), m_view(0, 1), m_view(0, 2));
    const QVector3D cam_u(m_view(1, 0), m_view(1, 1), m_view(1, 2));
    const QVector3D cam_b(m_view(2, 0), m_view(2, 1), m_view(2, 2));
    shader_->setUniformValue("u_key_dir", (cam_b * 0.78f + cam_r * 0.42f + cam_u * 0.46f).normalized());
    shader_->setUniformValue("u_fill_dir", (cam_b * 0.35f - cam_r * 0.72f - cam_u * 0.30f).normalized());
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
      shader_->setUniformValue("u_clip_plane", QVector4D(static_cast<float>(p[0]), static_cast<float>(p[1]),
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
        glPolygonOffset(1.5f, 1.5f);
      }
      glPolygonMode(GL_FRONT_AND_BACK, wire ? GL_LINE : GL_FILL);
      shader_->setUniformValue("u_alpha", xray ? 0.32f : 1.0f);
      shader_->setUniformValue("u_unlit", 0);
      glDrawArrays(GL_TRIANGLES, 0, tri_verts);
      glDisable(GL_POLYGON_OFFSET_FILL);
      if (render_mode_ == RenderMode::ShadedEdges) {
        // Draw triangle facet mesh edges cleanly on top of shaded geometry (Shaded+Edges)
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glLineWidth(1.0f);
        shader_->setUniformValue("u_use_override", 1);
        shader_->setUniformValue("u_override_col", QVector3D(tok.mesh_edge_overlay.r, tok.mesh_edge_overlay.g, tok.mesh_edge_overlay.b));
        shader_->setUniformValue("u_alpha", 0.35f);
        glDrawArrays(GL_TRIANGLES, 0, tri_verts);
        shader_->setUniformValue("u_use_override", 0);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
      }
      glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
      if (xray) { glDepthMask(GL_TRUE); glDisable(GL_BLEND); }
      glBindVertexArray(0);

      // Draw crisp CAD feature edges (surface boundaries + >=30 deg dihedral) in Shaded+Edges mode (GUI-4.3)
      if (render_mode_ == RenderMode::ShadedEdges && !feat_edge_vertex_data_.empty()) {
        glBindVertexArray(feat_edge_vao_);
        glLineWidth(1.4f);
        shader_->setUniformValue("u_use_override", 1);
        shader_->setUniformValue("u_override_col", QVector3D(tok.mesh_edge_overlay.r, tok.mesh_edge_overlay.g, tok.mesh_edge_overlay.b));
        shader_->setUniformValue("u_alpha", 0.90f);
        glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(feat_edge_vertex_data_.size() / 9));
        shader_->setUniformValue("u_use_override", 0);
        glBindVertexArray(0);
      }
    }

    if (!edge_vertex_data_.empty()) {
      glBindVertexArray(edge_vao_);
      glLineWidth(3.0f);
      glDepthFunc(GL_LEQUAL);
      shader_->setUniformValue("u_alpha", 1.0f);
      shader_->setUniformValue("u_unlit", 1);
      glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(edge_vertex_data_.size() / 9));
      glDepthFunc(GL_LESS);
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

    if (clip_on && !clip_gizmo_vertex_data_.empty()) {
      glBindVertexArray(clip_gizmo_vao_);
      glLineWidth(2.0f);
      shader_->setUniformValue("u_clip_enabled", 0);
      shader_->setUniformValue("u_alpha", 0.9f);
      shader_->setUniformValue("u_unlit", 1);
      glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(clip_gizmo_vertex_data_.size() / 9));
      glBindVertexArray(0);
    }

    if (clip_on) glDisable(GL_CLIP_DISTANCE0);
    shader_->release();
    glDisable(GL_DEPTH_TEST);
  }

  OverlayStats stats;
  stats.volumes = num_volumes_;
  stats.surfaces = num_surfaces_;
  stats.triangles = cached_mesh_.triangles.size();
  stats.open_edges = cached_mesh_.open_edges.size();
  stats.orthographic = camera_.is_orthographic();
  stats.dark_theme = dark_theme_;
  stats.has_box_select = box_selecting_;
  stats.box_select_rect = box_select_rect_;
  stats.hover_tooltip = hover_tooltip_;
  stats.hover_pos = hover_pos_;
  stats.world_units_per_px = (height() > 0) ? (camera_.distance() * 0.9 / height()) : 0.0;
  if (measure_stage_ == 2) {
    const QMatrix4x4 vp = m_proj * m_view;
    auto to_screen = [&](const Vec3& p) {
      const QVector4D clip = vp * QVector4D(static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z), 1.0f);
      const float w = (std::abs(clip.w()) > 1e-6f) ? clip.w() : 1.0f;
      return QPointF((clip.x() / w * 0.5f + 0.5f) * width(), (0.5f - clip.y() / w * 0.5f) * height());
    };
    const Vec3 d = measure_p2_ - measure_p1_;
    stats.has_measure = true;
    stats.measure_screen_a = to_screen(measure_p1_);
    stats.measure_screen_b = to_screen(measure_p2_);
    stats.measure_label = QString("L = %1 cm  (dX:%2 dY:%3 dZ:%4)")
                              .arg(length(d), 0, 'g', 5).arg(std::abs(d.x), 0, 'g', 4)
                              .arg(std::abs(d.y), 0, 'g', 4).arg(std::abs(d.z), 0, 'g', 4);
  }

  QPainter painter(this);
  paint_viewport_overlays(painter, size(), view, stats);
}

}  // namespace cad2dagmc::gui
