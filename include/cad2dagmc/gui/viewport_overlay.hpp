// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QPainter>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>

#include <array>
#include <cstddef>
#include <optional>
#include <utility>

namespace cad2dagmc::gui {

struct OverlayStats {
  std::size_t volumes = 0;
  std::size_t surfaces = 0;
  std::size_t triangles = 0;
  std::size_t open_edges = 0;
  bool orthographic = false;
  bool dark_theme = false;
  bool has_measure = false;
  QPointF measure_screen_a;
  QPointF measure_screen_b;
  QString measure_label;
};

struct ViewCubeHit {
  float yaw_deg = 45.0f;
  float pitch_deg = 30.0f;
  QString name;
};

// Draws the bottom-left XYZ axis triad, top-right shaded clickable 3D View Cube,
// 3D measurement overlay, bottom-right stats pill, and welcome card.
void paint_viewport_overlays(QPainter& p,
                             const QSize& size,
                             const std::array<float, 16>& view_mat,
                             const OverlayStats& stats);

// Returns a standard view if the user clicked a face on the shaded 3D View Cube
// or one of the quick-view pills.
std::optional<ViewCubeHit> hit_test_view_cube(const QPoint& pos,
                                              const QSize& size,
                                              const std::array<float, 16>& view_mat);

}  // namespace cad2dagmc::gui
