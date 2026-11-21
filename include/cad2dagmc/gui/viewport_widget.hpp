// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>
#include <QPoint>

#include <memory>
#include <vector>

#include "cad2dagmc/api/project.hpp"
#include "cad2dagmc/render/camera.hpp"

namespace cad2dagmc::gui {

class ViewportWidget : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
  Q_OBJECT
 public:
  explicit ViewportWidget(QWidget* parent = nullptr);
  ~ViewportWidget() override;

  void set_mesh(const api::MeshBuffer& mesh);
  void fit_view();
  void set_wireframe(bool enabled);
  void set_xray(bool enabled);
  void set_dark_theme(bool dark);
  void set_standard_view(float yaw_deg, float pitch_deg);

 protected:
  void initializeGL() override;
  void resizeGL(int w, int h) override;
  void paintGL() override;

  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;

 private:
  void upload_buffers();

  render::OrbitCamera camera_;
  BBox mesh_bbox_;
  std::vector<float> tri_vertex_data_;   // pos(3) + normal(3) + rgb(3)
  std::vector<float> edge_vertex_data_;  // open edges in red: pos(3) + normal(3) + rgb(3)
  bool buffers_dirty_ = false;
  bool wireframe_ = false;
  bool xray_ = false;
  bool dark_theme_ = false;
  QPoint last_mouse_;

  GLuint tri_vao_ = 0;
  GLuint tri_vbo_ = 0;
  GLuint edge_vao_ = 0;
  GLuint edge_vbo_ = 0;
  std::unique_ptr<QOpenGLShaderProgram> shader_;
};

}  // namespace cad2dagmc::gui
