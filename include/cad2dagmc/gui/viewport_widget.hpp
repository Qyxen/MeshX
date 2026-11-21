// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>
#include <QPoint>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "cad2dagmc/api/project.hpp"
#include "cad2dagmc/gui/viewport_scene.hpp"
#include "cad2dagmc/render/camera.hpp"

namespace cad2dagmc::gui {

class ViewportHud;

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
};

class ViewportWidget : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
  Q_OBJECT
 public:
  explicit ViewportWidget(QWidget* parent = nullptr);
  ~ViewportWidget() override;

  void set_mesh(const api::MeshBuffer& mesh);
  void set_scene(const api::MeshBuffer& mesh,
                 const std::vector<api::VolumeSummary>& volumes,
                 const std::vector<api::SurfaceSummary>& surfaces);

  void fit_view();
  void set_render_mode(RenderMode mode);
  void set_color_by(ColorByMode mode);
  void set_clip_plane(ClipAxis axis, float normalized_pos);
  void set_show_grid(bool show);
  void set_orthographic(bool ortho);
  void set_wireframe(bool enabled);
  void set_xray(bool enabled);
  void set_dark_theme(bool dark);
  void set_standard_view(float yaw_deg, float pitch_deg);

 protected:
  void initializeGL() override;
  void resizeGL(int w, int h) override;
  void paintGL() override;
  void resizeEvent(QResizeEvent* event) override;

  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;

 private:
  void rebuild_mesh_vertices();
  void upload_buffers();
  void layout_hud();

  render::OrbitCamera camera_;
  api::MeshBuffer cached_mesh_;
  std::map<std::uint32_t, std::string> vol_materials_;
  std::map<std::uint32_t, std::string> surf_bcs_;
  std::size_t num_volumes_ = 0;
  std::size_t num_surfaces_ = 0;
  BBox mesh_bbox_;

  std::vector<float> tri_vertex_data_;
  std::vector<float> edge_vertex_data_;
  std::vector<float> grid_vertex_data_;
  bool buffers_dirty_ = false;
  bool grid_dirty_ = true;

  RenderMode render_mode_ = RenderMode::ShadedEdges;
  ColorByMode color_by_ = ColorByMode::Volume;
  ClipAxis clip_axis_ = ClipAxis::None;
  float clip_pos_ = 0.5f;
  bool show_grid_ = true;
  bool dark_theme_ = false;
  QPoint last_mouse_;

  ViewportHud* hud_ = nullptr;

  GLuint bg_vao_ = 0;
  GLuint tri_vao_ = 0;
  GLuint tri_vbo_ = 0;
  GLuint edge_vao_ = 0;
  GLuint edge_vbo_ = 0;
  GLuint grid_vao_ = 0;
  GLuint grid_vbo_ = 0;
  std::unique_ptr<QOpenGLShaderProgram> bg_shader_;
  std::unique_ptr<QOpenGLShaderProgram> shader_;
};

}  // namespace cad2dagmc::gui
