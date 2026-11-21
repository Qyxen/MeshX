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
};

struct ViewCubeHit {
  float yaw_deg = 45.0f;
  float pitch_deg = 30.0f;
  QString name;
};

// Draws the bottom-left XYZ axis triad, top-right view cube + quick-view pills,
// bottom-right stats pill, and empty-state prompt using QPainter over OpenGL.
void paint_viewport_overlays(QPainter& p,
                             const QSize& size,
                             const std::array<float, 16>& view_mat,
                             const OverlayStats& stats);

// Returns a standard view if the user clicked one of the top-right View Cube pills.
std::optional<ViewCubeHit> hit_test_view_cube(const QPoint& pos, const QSize& size);

}  // namespace cad2dagmc::gui
