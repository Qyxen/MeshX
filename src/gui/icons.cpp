// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/icons.hpp"

#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include <cstdint>

#include "cad2dagmc/gui/design_tokens.hpp"

namespace cad2dagmc::gui {
namespace {

std::uint64_t cache_key(IconId id, const QColor& c, int size) {
  return (static_cast<std::uint64_t>(id) << 48) |
         (static_cast<std::uint64_t>(size & 0xFFFF) << 32) |
         static_cast<std::uint64_t>(c.rgba());
}

void draw_cube_faces(QPainter& p,
                     const QColor& top_c,
                     const QColor& left_c,
                     const QColor& right_c,
                     const QPen& pen) {
  QPolygonF top({{12, 3.2}, {20.2, 7.8}, {12, 12.4}, {3.8, 7.8}});
  QPolygonF left({{3.8, 7.8}, {12, 12.4}, {12, 20.8}, {3.8, 16.2}});
  QPolygonF right({{20.2, 7.8}, {12, 12.4}, {12, 20.8}, {20.2, 16.2}});
  p.setPen(pen);
  p.setBrush(top_c);
  p.drawPolygon(top);
  p.setBrush(left_c);
  p.drawPolygon(left);
  p.setBrush(right_c);
  p.drawPolygon(right);
}

QColor with_alpha(QColor c, int a) {
  c.setAlpha(a);
  return c;
}

}  // namespace

QIcon make_icon(IconId id, const QColor& color, int size) {
  static QHash<std::uint64_t, QIcon> cache;
  const std::uint64_t key = cache_key(id, color, size);
  if (auto it = cache.find(key); it != cache.end()) {
    return it.value();
  }

  constexpr qreal kDpr = 2.0;
  QPixmap pm(static_cast<int>(size * kDpr), static_cast<int>(size * kDpr));
  pm.setDevicePixelRatio(kDpr);
  pm.fill(Qt::transparent);

  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.scale(size / 24.0, size / 24.0);

  const Tokens& tok = active_tokens();
  const QColor c_blue(tok.status_info);
  const QColor c_teal(tok.status_bc);
  const QColor c_green(tok.status_pass);
  const QColor c_amber(tok.status_warn);
  const QColor c_red(tok.status_error);
  const QColor c_acc(tok.accent_primary);

  QPen pen(color, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  p.setPen(pen);
  p.setBrush(Qt::NoBrush);

  switch (id) {
    case IconId::AppLogo:
      draw_cube_faces(p, c_acc, c_teal, c_green, QPen(color, 1.3));
      break;
    case IconId::Import:
      p.setBrush(with_alpha(c_blue, 55));
      p.drawRoundedRect(QRectF(3.5, 13, 17, 7.5), 2, 2);
      p.setPen(QPen(c_blue, 2.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawLine(QPointF(12, 3), QPointF(12, 14.5));
      p.drawPolyline(QPolygonF({{8, 10.5}, {12, 14.5}, {16, 10.5}}));
      break;
    case IconId::Export:
      p.setBrush(with_alpha(c_green, 55));
      p.drawRoundedRect(QRectF(3.5, 13, 17, 7.5), 2, 2);
      p.setPen(QPen(c_green, 2.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawLine(QPointF(12, 14.5), QPointF(12, 3));
      p.drawPolyline(QPolygonF({{8, 7}, {12, 3}, {16, 7}}));
      break;
    case IconId::Open:
      p.setBrush(with_alpha(c_amber, 140));
      p.setPen(QPen(color, 1.5));
      p.drawPolygon(QPolygonF({{2.5, 7}, {9.5, 7}, {11.5, 9}, {21.5, 9}, {21.5, 19.5}, {2.5, 19.5}}));
      break;
    case IconId::Save:
      p.setBrush(with_alpha(c_blue, 110));
      p.drawRoundedRect(QRectF(3.5, 3.5, 17, 17), 2, 2);
      p.setBrush(QColor(tok.bg_surface));
      p.drawRect(QRectF(7.5, 3.5, 9, 5.5));
      p.drawRect(QRectF(6.5, 13, 11, 7.5));
      break;
    case IconId::Recipe:
      p.setBrush(with_alpha(c_teal, 50));
      p.drawRoundedRect(QRectF(4.5, 3, 15, 18), 2, 2);
      p.drawLine(QPointF(8, 8), QPointF(16, 8));
      p.drawLine(QPointF(8, 12), QPointF(16, 12));
      p.drawLine(QPointF(8, 16), QPointF(13, 16));
      break;
    case IconId::Script:
      p.setBrush(with_alpha(c_blue, 50));
      p.drawRoundedRect(QRectF(3, 4, 18, 16), 2, 2);
      p.setPen(QPen(c_acc, 2.0));
      p.drawPolyline(QPolygonF({{7, 9}, {10.5, 12}, {7, 15}}));
      p.drawLine(QPointF(12, 15), QPointF(17, 15));
      break;
    case IconId::RunAll:
    case IconId::Play:
      p.setBrush(c_green);
      p.setPen(QPen(color, 1.3));
      p.drawPolygon(QPolygonF({{6.5, 4.5}, {19.5, 12}, {6.5, 19.5}}));
      break;
    case IconId::Heal:
      p.setBrush(with_alpha(c_green, 65));
      p.drawRoundedRect(QRectF(3.5, 3.5, 17, 17), 4, 4);
      p.setPen(QPen(c_green, 2.2, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(12, 7.5), QPointF(12, 16.5));
      p.drawLine(QPointF(7.5, 12), QPointF(16.5, 12));
      break;
    case IconId::Imprint:
      p.setBrush(with_alpha(c_blue, 130));
      p.drawRoundedRect(QRectF(3, 5, 11, 11), 1.5, 1.5);
      p.setBrush(with_alpha(c_amber, 150));
      p.drawRoundedRect(QRectF(10, 8, 11, 11), 1.5, 1.5);
      break;
    case IconId::Materials:
      p.setBrush(with_alpha(c_amber, 170));
      p.drawEllipse(QPointF(8.5, 9.5), 5, 5);
      p.setBrush(with_alpha(c_teal, 170));
      p.drawEllipse(QPointF(15.5, 9.5), 5, 5);
      p.setBrush(with_alpha(c_green, 170));
      p.drawEllipse(QPointF(12, 15.2), 5, 5);
      break;
    case IconId::Boundary:
      p.setPen(QPen(c_teal, 2.2));
      p.drawLine(QPointF(5, 3.5), QPointF(5, 20.5));
      p.setPen(QPen(c_amber, 1.8));
      p.drawPolyline(QPolygonF({{18, 6}, {9, 12}, {18, 18}}));
      break;
    case IconId::Graveyard:
      p.setBrush(with_alpha(c_amber, 45));
      p.drawRect(QRectF(3, 3, 18, 18));
      p.setBrush(with_alpha(c_blue, 110));
      p.drawRect(QRectF(7.5, 7.5, 9, 9));
      break;
    case IconId::Facet: {
      QPolygonF hex({{12, 2.8}, {20.2, 7.4}, {20.2, 16.6}, {12, 21.2}, {3.8, 16.6}, {3.8, 7.4}});
      p.setBrush(with_alpha(c_teal, 110));
      p.drawPolygon(hex);
      p.drawLine(QPointF(12, 2.8), QPointF(12, 21.2));
      p.drawLine(QPointF(3.8, 7.4), QPointF(20.2, 16.6));
      p.drawLine(QPointF(20.2, 7.4), QPointF(3.8, 16.6));
      break;
    }
    case IconId::Verify:
      p.setBrush(with_alpha(c_green, 70));
      p.drawEllipse(QPointF(12, 12), 9, 9);
      p.setPen(QPen(c_green, 2.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolyline(QPolygonF({{7.8, 12.2}, {10.8, 15.4}, {16.5, 8.8}}));
      break;
    case IconId::PickVolume:
      draw_cube_faces(p, with_alpha(c_blue, 190), with_alpha(c_blue, 130),
                      with_alpha(c_blue, 90), QPen(color, 1.4));
      break;
    case IconId::PickSurface:
      draw_cube_faces(p, Qt::transparent, Qt::transparent,
                      with_alpha(c_amber, 210), QPen(color, 1.4));
      break;
    case IconId::Measure:
      p.setPen(QPen(c_amber, 2.0));
      p.drawLine(QPointF(3.5, 18.5), QPointF(20.5, 5.5));
      p.drawLine(QPointF(3.5, 14), QPointF(7, 18.5));
      p.drawLine(QPointF(9, 11), QPointF(12, 14.5));
      p.drawLine(QPointF(14.5, 7), QPointF(17.5, 10.5));
      break;
    case IconId::Shaded:
      draw_cube_faces(p, with_alpha(c_teal, 180), with_alpha(c_teal, 130),
                      with_alpha(c_teal, 85), QPen(color, 1.4));
      break;
    case IconId::Wireframe:
      p.setPen(QPen(c_blue, 1.5));
      draw_cube_faces(p, Qt::transparent, Qt::transparent, Qt::transparent, QPen(c_blue, 1.5));
      break;
    case IconId::XRay:
      draw_cube_faces(p, with_alpha(c_teal, 55), with_alpha(c_teal, 40),
                      with_alpha(c_teal, 30), QPen(c_teal, 1.3, Qt::DashLine));
      break;
    case IconId::FitView:
      p.setPen(QPen(c_blue, 1.8));
      p.drawPolyline(QPolygonF({{3.5, 9}, {3.5, 3.5}, {9, 3.5}}));
      p.drawPolyline(QPolygonF({{15, 3.5}, {20.5, 3.5}, {20.5, 9}}));
      p.drawPolyline(QPolygonF({{20.5, 15}, {20.5, 20.5}, {15, 20.5}}));
      p.drawPolyline(QPolygonF({{9, 20.5}, {3.5, 20.5}, {3.5, 15}}));
      p.setBrush(with_alpha(c_blue, 120));
      p.drawRect(QRectF(8.5, 8.5, 7, 7));
      break;
    case IconId::ViewIso:
      draw_cube_faces(p, with_alpha(c_amber, 160), with_alpha(c_blue, 150),
                      with_alpha(c_green, 150), QPen(color, 1.4));
      break;
    case IconId::ViewFront:
      draw_cube_faces(p, Qt::transparent, with_alpha(c_green, 200),
                      Qt::transparent, QPen(color, 1.4));
      break;
    case IconId::ViewRight:
      draw_cube_faces(p, Qt::transparent, Qt::transparent,
                      with_alpha(c_red, 200), QPen(color, 1.4));
      break;
    case IconId::ViewTop:
      draw_cube_faces(p, with_alpha(c_blue, 200), Qt::transparent,
                      Qt::transparent, QPen(color, 1.4));
      break;
    case IconId::Grid:
      p.drawRect(QRectF(3.5, 3.5, 17, 17));
      p.drawLine(QPointF(9.2, 3.5), QPointF(9.2, 20.5));
      p.drawLine(QPointF(14.8, 3.5), QPointF(14.8, 20.5));
      p.drawLine(QPointF(3.5, 9.2), QPointF(20.5, 9.2));
      p.drawLine(QPointF(3.5, 14.8), QPointF(20.5, 14.8));
      break;
    case IconId::Ortho:
      p.setBrush(with_alpha(c_blue, 60));
      p.drawRect(QRectF(4.5, 4.5, 15, 15));
      p.drawLine(QPointF(4.5, 12), QPointF(19.5, 12));
      p.drawLine(QPointF(12, 4.5), QPointF(12, 19.5));
      break;
    case IconId::ClipPlane:
      draw_cube_faces(p, with_alpha(c_blue, 90), with_alpha(c_blue, 60),
                      Qt::transparent, QPen(color, 1.3));
      p.setPen(QPen(c_red, 2.2));
      p.drawLine(QPointF(2.5, 12), QPointF(21.5, 12));
      break;
    case IconId::EyeOn:
      p.setBrush(with_alpha(c_blue, 60));
      p.drawEllipse(QPointF(12, 12), 8.5, 5.2);
      p.setBrush(c_blue);
      p.drawEllipse(QPointF(12, 12), 2.4, 2.4);
      break;
    case IconId::EyeOff:
      p.drawEllipse(QPointF(12, 12), 8.5, 5.2);
      p.setPen(QPen(c_red, 2.0));
      p.drawLine(QPointF(4, 20), QPointF(20, 4));
      break;
    case IconId::ThemeToggle:
      p.drawEllipse(QPointF(12, 12), 8, 8);
      p.setBrush(c_amber);
      p.drawChord(QRectF(4, 4, 16, 16), 90 * 16, 180 * 16);
      break;
    case IconId::Cancel:
      p.setPen(QPen(c_red, 2.2));
      p.drawLine(QPointF(6, 6), QPointF(18, 18));
      p.drawLine(QPointF(18, 6), QPointF(6, 18));
      break;
    case IconId::Trash:
      p.drawLine(QPointF(5, 7), QPointF(19, 7));
      p.drawRoundedRect(QRectF(7, 7, 10, 13), 1.5, 1.5);
      p.drawLine(QPointF(9.5, 4.5), QPointF(14.5, 4.5));
      break;
    case IconId::Eraser:
      p.setBrush(with_alpha(c_amber, 130));
      p.drawPolygon(QPolygonF({{5, 16}, {13, 6}, {19, 11}, {11, 20}, {5, 19}}));
      p.drawLine(QPointF(11, 20), QPointF(20, 20));
      break;
  }

  QIcon out(pm);
  cache.insert(key, out);
  return out;
}

}  // namespace cad2dagmc::gui
