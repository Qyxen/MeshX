// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/viewport_overlay.hpp"

#include <QFont>
#include <QPen>

#include <algorithm>
#include <cmath>
#include <vector>

namespace cad2dagmc::gui {
namespace {

struct ViewPill {
  QString label;
  float yaw_deg;
  float pitch_deg;
};

const std::array<ViewPill, 4>& view_pills() {
  static const std::array<ViewPill, 4> kPills = {{
      {"Iso", 45.0f, 30.0f},
      {"Top", 0.0f, 89.0f},
      {"Front", 0.0f, 0.0f},
      {"Right", 90.0f, 0.0f},
  }};
  return kPills;
}

QRect pill_rect_for(int idx, const QSize& size) {
  const int pill_w = 46;
  const int pill_h = 22;
  const int gap = 4;
  const int col = idx % 2;
  const int row = idx / 2;
  const int right_margin = 14;
  const int top_start = 88;
  const int x = size.width() - right_margin - (2 - col) * pill_w - (1 - col) * gap;
  const int y = top_start + row * (pill_h + gap);
  return QRect(x, y, pill_w, pill_h);
}

QPointF project_dir(const std::array<float, 16>& m,
                    float vx,
                    float vy,
                    float vz,
                    const QPointF& center,
                    float radius) {
  // Column-major 4x4 view matrix: row 0 = right, row 1 = up
  const float sx = m[0] * vx + m[4] * vy + m[8] * vz;
  const float sy = m[1] * vx + m[5] * vy + m[9] * vz;
  return QPointF(center.x() + sx * radius, center.y() - sy * radius);
}

void draw_xyz_triad(QPainter& p,
                    const QSize& size,
                    const std::array<float, 16>& m,
                    bool dark) {
  const QPointF origin(48.0, size.height() - 48.0);
  const float r = 30.0f;

  struct Axis {
    float x, y, z;
    QColor col;
    const char* name;
    float depth;
  };
  std::array<Axis, 3> axes = {{
      {1, 0, 0, QColor("#DC2626"), "X", m[2]},
      {0, 1, 0, QColor("#16A34A"), "Y", m[6]},
      {0, 0, 1, QColor("#2563EB"), "Z", m[10]},
  }};
  std::sort(axes.begin(), axes.end(),
            [](const Axis& a, const Axis& b) { return a.depth < b.depth; });

  p.setBrush(dark ? QColor(24, 28, 36, 175) : QColor(255, 255, 255, 190));
  p.setPen(QPen(dark ? QColor("#353C4A") : QColor("#D5DCE5"), 1.0));
  p.drawEllipse(origin, 38.0, 38.0);

  QFont f = p.font();
  f.setPointSize(8);
  f.setBold(true);
  p.setFont(f);

  for (const auto& ax : axes) {
    const QPointF tip = project_dir(m, ax.x, ax.y, ax.z, origin, r);
    p.setPen(QPen(ax.col, 2.2, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(origin, tip);
    p.setBrush(ax.col);
    p.drawEllipse(tip, 2.5, 2.5);
    const QPointF lbl = project_dir(m, ax.x, ax.y, ax.z, origin, r + 9.0f);
    p.drawText(QRectF(lbl.x() - 7, lbl.y() - 7, 14, 14), Qt::AlignCenter, ax.name);
  }
}

void draw_view_cube(QPainter& p,
                    const QSize& size,
                    const std::array<float, 16>& m,
                    bool dark) {
  const QPointF center(size.width() - 62.0, 48.0);
  const float r = 20.0f;

  // Background badge for wireframe orientation cube
  p.setBrush(dark ? QColor(24, 28, 36, 185) : QColor(255, 255, 255, 200));
  p.setPen(QPen(dark ? QColor("#353C4A") : QColor("#D5DCE5"), 1.0));
  p.drawRoundedRect(QRectF(center.x() - 34, center.y() - 32, 68, 64), 8, 8);

  // Project 8 corners of unit cube
  std::array<QPointF, 8> pts;
  for (int i = 0; i < 8; ++i) {
    const float x = (i & 1) ? 1.0f : -1.0f;
    const float y = (i & 2) ? 1.0f : -1.0f;
    const float z = (i & 4) ? 1.0f : -1.0f;
    pts[i] = project_dir(m, x, y, z, center, r * 0.72f);
  }
  static constexpr int kEdges[12][2] = {
      {0, 1}, {2, 3}, {4, 5}, {6, 7},
      {0, 2}, {1, 3}, {4, 6}, {5, 7},
      {0, 4}, {1, 5}, {2, 6}, {3, 7},
  };
  p.setPen(QPen(dark ? QColor("#94A3B8") : QColor("#334155"), 1.3));
  for (const auto& e : kEdges) {
    p.drawLine(pts[e[0]], pts[e[1]]);
  }

  // Highlight +Z top face corners in accent blue
  p.setPen(QPen(QColor("#2563EB"), 1.8));
  p.drawLine(pts[4], pts[5]);
  p.drawLine(pts[5], pts[7]);
  p.drawLine(pts[7], pts[6]);
  p.drawLine(pts[6], pts[4]);

  // Quick-view clickable pills below the cube
  QFont f = p.font();
  f.setPointSize(8);
  f.setBold(false);
  p.setFont(f);
  const auto& pills = view_pills();
  for (int i = 0; i < static_cast<int>(pills.size()); ++i) {
    const QRect rc = pill_rect_for(i, size);
    p.setBrush(dark ? QColor(37, 42, 52, 210) : QColor(255, 255, 255, 220));
    p.setPen(QPen(dark ? QColor("#353C4A") : QColor("#CBD5E1"), 1.0));
    p.drawRoundedRect(rc, 4, 4);
    p.setPen(dark ? QColor("#E2E8F0") : QColor("#1E293B"));
    p.drawText(rc, Qt::AlignCenter, pills[i].label);
  }
}

void draw_stats_pill(QPainter& p, const QSize& size, const OverlayStats& st) {
  const QString proj = st.orthographic ? "Ortho" : "Persp";
  QString text = QString("%1 vols  |  %2 surfs  |  %3 tris  |  %4")
                     .arg(st.volumes)
                     .arg(st.surfaces)
                     .arg(st.triangles)
                     .arg(proj);
  if (st.open_edges > 0) {
    text += QString("  |  %1 open edges").arg(st.open_edges);
  }

  QFont f = p.font();
  f.setPointSize(9);
  p.setFont(f);
  const QFontMetrics fm(f);
  const int w = fm.horizontalAdvance(text) + 22;
  const int h = 24;
  const QRect rc(size.width() - w - 14, size.height() - h - 12, w, h);

  p.setBrush(st.dark_theme ? QColor(24, 28, 36, 195) : QColor(255, 255, 255, 215));
  p.setPen(QPen(st.dark_theme ? QColor("#353C4A") : QColor("#D5DCE5"), 1.0));
  p.drawRoundedRect(rc, 6, 6);
  p.setPen(st.open_edges > 0 ? QColor("#DC2626")
                             : (st.dark_theme ? QColor("#CBD5E1") : QColor("#334155")));
  p.drawText(rc, Qt::AlignCenter, text);
}

}  // namespace

void paint_viewport_overlays(QPainter& p,
                             const QSize& size,
                             const std::array<float, 16>& view_mat,
                             const OverlayStats& stats) {
  p.setRenderHint(QPainter::Antialiasing, true);
  draw_xyz_triad(p, size, view_mat, stats.dark_theme);
  draw_view_cube(p, size, view_mat, stats.dark_theme);
  draw_stats_pill(p, size, stats);

  if (stats.triangles == 0) {
    const int cw = 420;
    const int ch = 82;
    const QRect card((size.width() - cw) / 2, (size.height() - ch) / 2, cw, ch);
    p.setBrush(stats.dark_theme ? QColor(24, 28, 36, 210) : QColor(255, 255, 255, 228));
    p.setPen(QPen(stats.dark_theme ? QColor("#363E4E") : QColor("#CBD5E1"), 1.0));
    p.drawRoundedRect(card, 12, 12);

    QFont title_f = p.font();
    title_f.setPointSize(12);
    title_f.setBold(true);
    p.setFont(title_f);
    p.setPen(stats.dark_theme ? QColor("#F1F5F9") : QColor("#0F172A"));
    p.drawText(QRect(card.left(), card.top() + 14, cw, 24), Qt::AlignCenter,
               "cad2dagmc — 3D Workspace");

    QFont sub_f = p.font();
    sub_f.setPointSize(9);
    sub_f.setBold(false);
    p.setFont(sub_f);
    p.setPen(stats.dark_theme ? QColor("#94A3B8") : QColor("#64748B"));
    p.drawText(QRect(card.left() + 12, card.top() + 42, cw - 24, 26), Qt::AlignCenter,
               "Drop a STEP, IGES, BREP, H5M, VTK, or STL file here — or click Import");
  }
}

std::optional<ViewCubeHit> hit_test_view_cube(const QPoint& pos, const QSize& size) {
  const auto& pills = view_pills();
  for (int i = 0; i < static_cast<int>(pills.size()); ++i) {
    if (pill_rect_for(i, size).contains(pos)) {
      return ViewCubeHit{pills[i].yaw_deg, pills[i].pitch_deg, pills[i].label};
    }
  }
  return std::nullopt;
}

}  // namespace cad2dagmc::gui
