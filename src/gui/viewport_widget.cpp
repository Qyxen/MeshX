// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/viewport_widget.hpp"

#include <QMatrix4x4>
#include <QMouseEvent>
#include <QWheelEvent>

#include <array>

#include "cad2dagmc/core/predicates.hpp"

namespace cad2dagmc::gui {
namespace {

constexpr const char* kVertShader = R"(
#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_norm;
layout(location = 2) in vec3 a_col;
uniform mat4 u_mvp;
out vec3 v_norm;
out vec3 v_col;
void main() {
  v_norm = a_norm;
  v_col = a_col;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

constexpr const char* kFragShader = R"(
#version 330 core
in vec3 v_norm;
in vec3 v_col;
uniform float u_alpha;
uniform int u_unlit;
out vec4 frag_color;
void main() {
  if (u_unlit != 0) {
    frag_color = vec4(v_col, 1.0);
    return;
  }
  vec3 n = normalize(v_norm);
  vec3 l1 = normalize(vec3(0.6, 0.7, 0.8));
  vec3 l2 = normalize(vec3(-0.5, -0.4, 0.6));
  float diff = 0.25 + 0.55 * abs(dot(n, l1)) + 0.20 * abs(dot(n, l2));
  frag_color = vec4(v_col * diff, u_alpha);
}
)";

Rgb palette_color(std::uint32_t id) {
  static constexpr std::array<Rgb, 8> kPalette = {{
      {0.35f, 0.62f, 0.85f},
      {0.90f, 0.55f, 0.25f},
      {0.40f, 0.78f, 0.45f},
      {0.82f, 0.38f, 0.42f},
      {0.65f, 0.50f, 0.85f},
      {0.85f, 0.78f, 0.32f},
      {0.35f, 0.78f, 0.78f},
      {0.78f, 0.55f, 0.70f},
  }};
  return kPalette[id % kPalette.size()];
}

}  // namespace

ViewportWidget::ViewportWidget(QWidget* parent) : QOpenGLWidget(parent) {
  setMinimumSize(400, 300);
}

ViewportWidget::~ViewportWidget() {
  makeCurrent();
  if (tri_vbo_) glDeleteBuffers(1, &tri_vbo_);
  if (tri_vao_) glDeleteVertexArrays(1, &tri_vao_);
  if (edge_vbo_) glDeleteBuffers(1, &edge_vbo_);
  if (edge_vao_) glDeleteVertexArrays(1, &edge_vao_);
  doneCurrent();
}

void ViewportWidget::set_mesh(const api::MeshBuffer& mesh) {
  tri_vertex_data_.clear();
  edge_vertex_data_.clear();
  mesh_bbox_ = BBox{};

  tri_vertex_data_.reserve(mesh.triangles.size() * 27);
  for (std::size_t i = 0; i < mesh.triangles.size(); ++i) {
    const auto& t = mesh.triangles[i];
    const Vec3& a = mesh.nodes[t[0]];
    const Vec3& b = mesh.nodes[t[1]];
    const Vec3& c = mesh.nodes[t[2]];
    mesh_bbox_.expand(a);
    mesh_bbox_.expand(b);
    mesh_bbox_.expand(c);

    const Vec3 n = triangle_normal(a, b, c);
    const std::uint32_t vid =
        (i < mesh.tri_volume_ids.size()) ? mesh.tri_volume_ids[i] : 0;
    const Rgb col = palette_color(vid);
    const std::array<Vec3, 3> pts = {a, b, c};
    for (const Vec3& p : pts) {
      tri_vertex_data_.push_back(static_cast<float>(p.x));
      tri_vertex_data_.push_back(static_cast<float>(p.y));
      tri_vertex_data_.push_back(static_cast<float>(p.z));
      tri_vertex_data_.push_back(static_cast<float>(n.x));
      tri_vertex_data_.push_back(static_cast<float>(n.y));
      tri_vertex_data_.push_back(static_cast<float>(n.z));
      tri_vertex_data_.push_back(col.r);
      tri_vertex_data_.push_back(col.g);
      tri_vertex_data_.push_back(col.b);
    }
  }

  for (const auto& [p0, p1] : mesh.open_edges) {
    for (const Vec3& p : {p0, p1}) {
      edge_vertex_data_.push_back(static_cast<float>(p.x));
      edge_vertex_data_.push_back(static_cast<float>(p.y));
      edge_vertex_data_.push_back(static_cast<float>(p.z));
      edge_vertex_data_.push_back(0.0f);
      edge_vertex_data_.push_back(0.0f);
      edge_vertex_data_.push_back(1.0f);
      edge_vertex_data_.push_back(1.0f);  // Bright red open edges
      edge_vertex_data_.push_back(0.1f);
      edge_vertex_data_.push_back(0.1f);
    }
  }

  buffers_dirty_ = true;
  fit_view();
  update();
}

void ViewportWidget::fit_view() {
  camera_.fit_bbox(mesh_bbox_);
  update();
}

void ViewportWidget::set_wireframe(bool enabled) {
  wireframe_ = enabled;
  update();
}

void ViewportWidget::set_xray(bool enabled) {
  xray_ = enabled;
  update();
}

void ViewportWidget::set_dark_theme(bool dark) {
  dark_theme_ = dark;
  update();
}

void ViewportWidget::set_standard_view(float yaw_deg, float pitch_deg) {
  camera_.set_standard_view(yaw_deg, pitch_deg);
  update();
}

void ViewportWidget::initializeGL() {
  initializeOpenGLFunctions();
  glEnable(GL_DEPTH_TEST);

  shader_ = std::make_unique<QOpenGLShaderProgram>();
  shader_->addShaderFromSourceCode(QOpenGLShader::Vertex, kVertShader);
  shader_->addShaderFromSourceCode(QOpenGLShader::Fragment, kFragShader);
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
}

void ViewportWidget::upload_buffers() {
  if (!buffers_dirty_) return;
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

void ViewportWidget::resizeGL(int w, int h) {
  glViewport(0, 0, w, h);
}

void ViewportWidget::paintGL() {
  upload_buffers();
  if (dark_theme_) {
    glClearColor(0.11f, 0.13f, 0.16f, 1.0f);
  } else {
    glClearColor(0.93f, 0.95f, 0.97f, 1.0f);
  }
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  if (!shader_ || !shader_->isLinked()) return;

  const float aspect =
      (height() > 0) ? (static_cast<float>(width()) / height()) : 1.0f;
  const auto proj = camera_.projection_matrix(aspect);
  const auto view = camera_.view_matrix();

  QMatrix4x4 m_proj;
  QMatrix4x4 m_view;
  for (int c = 0; c < 4; ++c) {
    for (int r = 0; r < 4; ++r) {
      m_proj(r, c) = proj[c * 4 + r];
      m_view(r, c) = view[c * 4 + r];
    }
  }
  const QMatrix4x4 mvp = m_proj * m_view;

  shader_->bind();
  shader_->setUniformValue("u_mvp", mvp);

  if (!tri_vertex_data_.empty()) {
    glBindVertexArray(tri_vao_);
    if (xray_) {
      glEnable(GL_BLEND);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
      glDepthMask(GL_FALSE);
    }
    glPolygonMode(GL_FRONT_AND_BACK, wireframe_ ? GL_LINE : GL_FILL);
    shader_->setUniformValue("u_alpha", xray_ ? 0.35f : 1.0f);
    shader_->setUniformValue("u_unlit", 0);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(tri_vertex_data_.size() / 9));
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    if (xray_) {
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

  shader_->release();
}

void ViewportWidget::mousePressEvent(QMouseEvent* event) {
  last_mouse_ = event->pos();
}

void ViewportWidget::mouseMoveEvent(QMouseEvent* event) {
  const QPoint delta = event->pos() - last_mouse_;
  last_mouse_ = event->pos();
  if (event->buttons() & Qt::LeftButton) {
    camera_.orbit(static_cast<float>(delta.x()), static_cast<float>(delta.y()));
    update();
  } else if (event->buttons() & (Qt::MiddleButton | Qt::RightButton)) {
    camera_.pan(static_cast<float>(delta.x()), static_cast<float>(delta.y()));
    update();
  }
}

void ViewportWidget::wheelEvent(QWheelEvent* event) {
  const float steps = static_cast<float>(event->angleDelta().y()) / 120.0f;
  camera_.zoom(steps);
  update();
}

}  // namespace cad2dagmc::gui
