// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QElapsedTimer>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>
#include <QPoint>
#include <QRect>
#include <QString>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "meshx/api/project.hpp"
#include "meshx/core/bvh.hpp"
#include "meshx/gui/viewport_scene.hpp"
#include "meshx/render/camera.hpp"

namespace meshx::gui {

class ViewportHud;
class ViewportLeftToolbar;

enum class RenderMode {
  ShadedEdges = 0,
  Shaded = 1,
  Wireframe = 2,
  XRay = 3,
};

enum class ClipAxis {
  None = 0,
  X = 1,
  Y = 2,
  Z = 3,
  View = 4,
};

enum class PickMode {
  Volume = 0,
  Surface = 1,
  Measure = 2,
};

enum class MeasurePlane {
  Dist3D = 0,
  XY = 1,
  YZ = 2,
  XZ = 3,
};

class ViewportWidget : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
  Q_OBJECT
 public:
  explicit ViewportWidget(QWidget* parent = nullptr);
  ~ViewportWidget() override;

  void set_mesh(const api::MeshBuffer& mesh);
  void set_scene(const api::MeshBuffer& mesh,
                 const std::vector<api::VolumeSummary>& volumes,
                 const std::vector<api::SurfaceSummary>& surfaces,
                 bool fit_camera = false);
  void update_attributes(const std::vector<api::VolumeSummary>& volumes,
                         const std::vector<api::SurfaceSummary>& surfaces);
  Vec3 camera_target() const { return camera_.target(); }
  float camera_distance() const { return camera_.distance(); }
  std::size_t geometry_rebuild_count() const { return geometry_rebuild_count_; }
  std::size_t color_update_count() const { return color_update_count_; }

  void fit_view();
  void focus_point(const Vec3& pt);
  void set_render_mode(RenderMode mode);
  void set_color_by(ColorByMode mode);
  void set_clip_plane(ClipAxis axis, float normalized_pos);
  void flip_clip_plane();
  ClipAxis clip_axis() const { return clip_axis_; }
  float clip_position() const { return clip_pos_; }
  void set_show_grid(bool show);
  void set_graveyard_preview(bool enabled, double margin_fraction = 0.20, double thickness = 5.0);
  void set_orthographic(bool ortho);
  void set_wireframe(bool enabled);
  void set_xray(bool enabled);
  void set_dark_theme(bool dark);
  void set_standard_view(float yaw_deg, float pitch_deg);
  bool save_screenshot(const QString& png_path);

  void set_selected_volumes(const std::set<std::uint32_t>& vols);
  void set_selected_surface(std::uint32_t surf_id);
  void set_hidden_volumes(const std::set<std::uint32_t>& vols);
  void set_pick_mode(PickMode mode);
  void set_measure_plane(MeasurePlane plane);
  MeasurePlane measure_plane() const { return measure_plane_; }
  void clear_measurement();
  const std::set<std::uint32_t>& selected_volumes() const { return selected_volumes_; }
  const std::set<std::uint32_t>& hidden_volumes() const { return hidden_volumes_; }
  void hide_selected();
  void isolate_selected();
  void show_all_volumes();
  void zoom_to_selection();

 signals:
  void selection_changed(const std::set<std::uint32_t>& selected_volumes);
  void surface_selected(std::uint32_t surface_id);
  void visibility_changed(const std::set<std::uint32_t>& hidden_volumes);
  void assign_material_requested(const std::set<std::uint32_t>& volume_ids);
  void cursor_world_moved(bool valid, Vec3 pos);
  void pick_mode_changed(int mode);
  void render_mode_changed(RenderMode mode);
  void color_by_changed(ColorByMode mode);
  void clip_axis_changed(ClipAxis axis);
  void grid_toggled(bool show);
  void ortho_toggled(bool ortho);
  void measure_plane_changed(MeasurePlane plane);

 protected:
  void initializeGL() override;
  void resizeGL(int w, int h) override;
  void paintGL() override;
  void resizeEvent(QResizeEvent* event) override;

  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;

 private:
  void rebuild_mesh_vertices();
  void recolor_mesh_vertices();
  void setup_tet_slice_gl();
  void destroy_tet_slice_gl();
  void rebuild_and_upload_tet_slice();
  void draw_tet_slice();
  void upload_buffers();
  void layout_hud();
  bool screen_ray(const QPoint& pos, Vec3& origin, Vec3& dir) const;
  PickResult pick_at(const QPoint& pos) const;
  bool pick_measure_point(const QPoint& pos, bool ortho_lock, Vec3& out_pt) const;
  std::array<double, 4> active_clip_plane() const;
  double active_clip_world_coord() const;
  bool hit_test_clip_gizmo(const QPoint& pos) const;
  void drag_clip_plane(const QPoint& from, const QPoint& to);
  void show_context_menu(const QPoint& global_pos);

  render::OrbitCamera camera_;
  api::MeshBuffer cached_mesh_;
  Bvh mesh_bvh_;
  std::map<std::uint32_t, std::string> vol_materials_;
  std::map<std::uint32_t, std::string> vol_names_;
  std::map<std::uint32_t, double> vol_volumes_;
  std::map<std::uint32_t, std::string> surf_bcs_;
  std::size_t num_volumes_ = 0;
  std::size_t num_surfaces_ = 0;
  BBox mesh_bbox_;

  std::vector<float> tri_vertex_data_;
  std::vector<float> tri_id_data_;
  std::vector<float> tri_quality_data_;
  std::vector<float> feat_edge_vertex_data_;
  std::vector<float> edge_vertex_data_;
  std::vector<float> grid_vertex_data_;
  std::vector<float> graveyard_vertex_data_;
  std::vector<float> clip_gizmo_vertex_data_;
  std::vector<float> tet_slice_tri_data_;
  std::vector<float> tet_slice_edge_data_;
  std::size_t geometry_rebuild_count_ = 0;
  std::size_t color_update_count_ = 0;
  bool buffers_dirty_ = false;
  bool colors_dirty_ = false;
  bool grid_dirty_ = true;
  bool graveyard_dirty_ = false;
  bool clip_gizmo_dirty_ = false;
  bool tet_slice_dirty_ = false;
  bool show_graveyard_ = false;
  double graveyard_margin_ = 0.20;
  double graveyard_thickness_ = 5.0;

  RenderMode render_mode_ = RenderMode::ShadedEdges;
  ColorByMode color_by_ = ColorByMode::Volume;
  ClipAxis clip_axis_ = ClipAxis::None;
  float clip_pos_ = 0.5f;
  float clip_drag_start_pos_ = 0.5f;
  bool clip_flipped_ = false;
  bool clip_dragging_ = false;
  bool show_grid_ = false;
  bool dark_theme_ = false;
  QPoint press_mouse_;
  QPoint last_mouse_;
  bool mouse_dragged_ = false;
  bool box_selecting_ = false;
  QRect box_select_rect_;
  QElapsedTimer hover_timer_;
  QString hover_tooltip_;
  QPoint hover_pos_;
  std::set<std::uint32_t> selected_volumes_;
  std::set<std::uint32_t> hidden_volumes_;
  std::uint32_t hovered_volume_ = 0;
  std::uint32_t selected_surface_ = 0;
  PickMode pick_mode_ = PickMode::Volume;
  MeasurePlane measure_plane_ = MeasurePlane::Dist3D;
  int measure_stage_ = 0;
  Vec3 measure_p1_;
  Vec3 measure_p2_;
  bool measure_hover_valid_ = false;
  Vec3 measure_hover_pt_;

  ViewportHud* hud_ = nullptr;
  ViewportLeftToolbar* left_tb_ = nullptr;

  GLuint bg_vao_ = 0;
  GLuint tri_vao_ = 0;
  GLuint tri_vbo_ = 0;
  GLuint feat_edge_vao_ = 0;
  GLuint feat_edge_vbo_ = 0;
  GLuint edge_vao_ = 0;
  GLuint edge_vbo_ = 0;
  GLuint grid_vao_ = 0;
  GLuint grid_vbo_ = 0;
  GLuint graveyard_vao_ = 0;
  GLuint graveyard_vbo_ = 0;
  GLuint clip_gizmo_vao_ = 0;
  GLuint clip_gizmo_vbo_ = 0;
  GLuint tet_slice_tri_vao_ = 0;
  GLuint tet_slice_tri_vbo_ = 0;
  GLuint tet_slice_edge_vao_ = 0;
  GLuint tet_slice_edge_vbo_ = 0;
  std::unique_ptr<QOpenGLShaderProgram> bg_shader_;
  std::unique_ptr<QOpenGLShaderProgram> shader_;
};

}  // namespace meshx::gui
