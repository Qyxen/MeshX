// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/viewport_overlay.hpp"

#include <QFont>
#include <QPen>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <vector>

namespace cad2dagmc::gui {
namespace {

struct CubeFaceDef {
  const char* label;
  int idx[4];
  float nx, ny, nz;
  float yaw_deg;
  float pitch_deg;
};

const std::array<CubeFaceDef, 6>& cube_faces() {
  static constexpr std::array<CubeFaceDef, 6> kFaces = {{
      {"FRONT", {1, 3, 7, 5},  1,  0,  0,   0.0f,   0.0f},
      {"BACK",  {2, 0, 4, 6}, -1,  0,  0, 180.0f,   0.0f},
      {"RIGHT", {3, 2, 6, 7},  0,  1,  0,  90.0f,   0.0f},
      {"LEFT",  {0, 1, 5, 4},  0, -1,  0, -90.0f,   0.0f},
      {"TOP",   {4, 5, 7, 6},  0,  0,  1,   0.0f,  89.0f},
      {"BOT",   {0, 2, 3, 1},  0,  0, -1,   0.0f, -89.0f},
  }};
  return kFaces;
}

QPointF project_dir(const std::array<float, 16>& m,
                    float vx,
                    float vy,
                    float vz,
                    const QPointF& center,
                    float radius) {
  const float sx = m[0] * vx + m[4] * vy + m[8] * vz;
  const float sy = m[1] * vx + m[5] * vy + m[9] * vz;
  return QPointF(center.x() + sx * radius, center.y() - sy * radius);
}

float view_z(const std::array<float, 16>& m, float vx, float vy, float vz) {
  return m[2] * vx + m[6] * vy + m[10] * vz;
}

QRect iso_pill_rect(const QSize& size) {
  return QRect(size.width() - 96, 102, 76, 22);
}

struct ProjectedFace {
  QPolygonF poly;
  QPointF center;
  float depth;
  const CubeFaceDef* def;
};

std::vector<ProjectedFace> build_visible_cube_faces(const QSize& size,
                                                    const std::array<float, 16>& m) {
  const QPointF ctr(size.width() - 58.0, 56.0);
  const float r = 24.0f;
  std::array<QPointF, 8> pts;
  for (int i = 0; i < 8; ++i) {
    const float x = (i & 1) ? 1.0f : -1.0f;
    const float y = (i & 2) ? 1.0f : -1.0f;
    const float z = (i & 4) ? 1.0f : -1.0f;
    pts[i] = project_dir(m, x, y, z, ctr, r);
  }

  std::vector<ProjectedFace> vis;
  for (const auto& f : cube_faces()) {
    const float nz = view_z(m, f.nx, f.ny, f.nz);
    if (nz <= 0.05f) continue;  // Back-face culled
    QPolygonF poly;
    QPointF avg(0, 0);
    for (int k = 0; k < 4; ++k) {
      poly << pts[f.idx[k]];
      avg += pts[f.idx[k]];
    }
    vis.push_back(ProjectedFace{poly, avg / 4.0, nz, &f});
  }
  std::sort(vis.begin(), vis.end(),
            [](const ProjectedFace& a, const ProjectedFace& b) { return a.depth < b.depth; });
  return vis;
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

  p.setBrush(dark ? QColor(24, 28, 36, 185) : QColor(255, 255, 255, 210));
  p.setPen(QPen(dark ? QColor("#353C4A") : QColor("#CBD5E1"), 1.0));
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

void draw_shaded_view_cube(QPainter& p,
                           const QSize& size,
                           const std::array<float, 16>& m,
                           bool dark) {
  const auto faces = build_visible_cube_faces(size, m);
  QFont f = p.font();
  f.setPointSize(7);
  f.setBold(true);
  p.setFont(f);

  for (const auto& pf : faces) {
    const int shade = static_cast<int>(200 + 50 * std::clamp(pf.depth, 0.0f, 1.0f));
    const QColor fill = dark ? QColor(shade / 5, shade / 5 + 5, shade / 4 + 12, 235)
                             : QColor(shade, shade + 2, std::min(255, shade + 6), 240);
    p.setBrush(fill);
    p.setPen(QPen(dark ? QColor("#475569") : QColor("#64748B"), 1.2));
    p.drawPolygon(pf.poly);

    p.setPen(dark ? QColor("#E2E8F0") : QColor("#1E293B"));
    p.drawText(QRectF(pf.center.x() - 22, pf.center.y() - 8, 44, 16),
               Qt::AlignCenter, pf.def->label);
  }

  // Isometric home pill below cube
  const QRect rc = iso_pill_rect(size);
  p.setBrush(dark ? QColor(30, 35, 45, 220) : QColor(255, 255, 255, 232));
  p.setPen(QPen(dark ? QColor("#475569") : QColor("#CBD5E1"), 1.0));
  p.drawRoundedRect(rc, 5, 5);
  f.setPointSize(8);
  f.setBold(false);
  p.setFont(f);
  p.setPen(dark ? QColor("#E2E8F0") : QColor("#1E293B"));
  p.drawText(rc, Qt::AlignCenter, "Isometric");
}

void draw_measure_overlay(QPainter& p, const OverlayStats& st) {
  if (!st.has_measure) return;
  p.setPen(QPen(QColor("#D97706"), 2.4, Qt::DashLine, Qt::RoundCap));
  p.drawLine(st.measure_screen_a, st.measure_screen_b);
  p.setBrush(QColor("#F59E0B"));
  p.setPen(QPen(QColor("#FFFFFF"), 1.5));
  p.drawEllipse(st.measure_screen_a, 4.5, 4.5);
  p.drawEllipse(st.measure_screen_b, 4.5, 4.5);

  const QPointF mid = (st.measure_screen_a + st.measure_screen_b) * 0.5;
  QFont f = p.font();
  f.setPointSize(9);
  f.setBold(true);
  p.setFont(f);
  const QFontMetrics fm(f);
  const int w = fm.horizontalAdvance(st.measure_label) + 16;
  const QRectF badge(mid.x() - w * 0.5, mid.y() - 24, w, 22);
  p.setBrush(QColor(15, 23, 42, 225));
  p.setPen(QPen(QColor("#F59E0B"), 1.2));
  p.drawRoundedRect(badge, 5, 5);
  p.setPen(QColor("#FEF3C7"));
  p.drawText(badge, Qt::AlignCenter, st.measure_label);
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
  f.setBold(false);
  p.setFont(f);
  const QFontMetrics fm(f);
  const int w = fm.horizontalAdvance(text) + 22;
  const int h = 24;
  const QRect rc(size.width() - w - 14, size.height() - h - 12, w, h);

  p.setBrush(st.dark_theme ? QColor(24, 28, 36, 195) : QColor(255, 255, 255, 222));
  p.setPen(QPen(st.dark_theme ? QColor("#353C4A") : QColor("#CBD5E1"), 1.0));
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
  draw_measure_overlay(p, stats);
  draw_xyz_triad(p, size, view_mat, stats.dark_theme);
  draw_shaded_view_cube(p, size, view_mat, stats.dark_theme);
  draw_stats_pill(p, size, stats);

  if (stats.triangles == 0) {
    const int cw = 430;
    const int ch = 84;
    const QRect card((size.width() - cw) / 2, (size.height() - ch) / 2, cw, ch);
    p.setBrush(stats.dark_theme ? QColor(24, 28, 36, 215) : QColor(255, 255, 255, 232));
    p.setPen(QPen(stats.dark_theme ? QColor("#363E4E") : QColor("#CBD5E1"), 1.0));
    p.drawRoundedRect(card, 12, 12);

    QFont title_f = p.font();
    title_f.setPointSize(12);
    title_f.setBold(true);
    p.setFont(title_f);
    p.setPen(stats.dark_theme ? QColor("#F1F5F9") : QColor("#0F172A"));
    p.drawText(QRect(card.left(), card.top() + 14, cw, 24), Qt::AlignCenter,
               "cad2dagmc — CAD to Watertight DAGMC");

    QFont sub_f = p.font();
    sub_f.setPointSize(9);
    sub_f.setBold(false);
    p.setFont(sub_f);
    p.setPen(stats.dark_theme ? QColor("#94A3B8") : QColor("#64748B"));
    p.drawText(QRect(card.left() + 12, card.top() + 44, cw - 24, 26), Qt::AlignCenter,
               "Drop a STEP, IGES, BREP, H5M, VTK, or STL file here — or click Import");
  }
}

std::optional<ViewCubeHit> hit_test_view_cube(const QPoint& pos,
                                              const QSize& size,
                                              const std::array<float, 16>& view_mat) {
  if (iso_pill_rect(size).contains(pos)) {
    return ViewCubeHit{45.0f, 30.0f, "Iso"};
  }
  const auto faces = build_visible_cube_faces(size, view_mat);
  for (auto it = faces.rbegin(); it != faces.rend(); ++it) {
    if (it->poly.containsPoint(QPointF(pos), Qt::OddEvenFill)) {
      return ViewCubeHit{it->def->yaw_deg, it->def->pitch_deg, it->def->label};
    }
  }
  return std::nullopt;
}

}  // namespace cad2dagmc::gui
