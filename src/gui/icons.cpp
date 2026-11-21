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

void draw_cube_outline(QPainter& p) {
  QPolygonF top({{12, 3.5}, {20, 8}, {12, 12.5}, {4, 8}});
  QPolygonF left({{4, 8}, {12, 12.5}, {12, 20.5}, {4, 16}});
  QPolygonF right({{20, 8}, {12, 12.5}, {12, 20.5}, {20, 16}});
  p.drawPolygon(top);
  p.drawPolygon(left);
  p.drawPolygon(right);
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

  QPen pen(color, 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  p.setPen(pen);
  p.setBrush(Qt::NoBrush);

  const Tokens& tok = active_tokens();
  QColor fill_subtle = color;
  fill_subtle.setAlpha(65);

  switch (id) {
    case IconId::AppLogo: {
      QPolygonF top({{12, 3}, {20, 7.5}, {12, 12}, {4, 7.5}});
      QPolygonF left({{4, 7.5}, {12, 12}, {12, 21}, {4, 16.5}});
      QPolygonF right({{20, 7.5}, {12, 12}, {12, 21}, {20, 16.5}});
      p.setBrush(QColor(tok.accent_primary));
      p.setPen(QPen(QColor(tok.accent_hover), 1.3));
      p.drawPolygon(top);
      p.setBrush(QColor(tok.status_info));
      p.drawPolygon(left);
      p.setBrush(QColor(tok.status_pass));
      p.drawPolygon(right);
      p.setPen(QPen(QColor(tok.text_on_accent), 1.2));
      p.drawLine(QPointF(12, 12), QPointF(20, 16.5));
      p.drawLine(QPointF(20, 7.5), QPointF(12, 21));
      break;
    }
    case IconId::Import:
      p.drawRoundedRect(QRectF(4, 13, 16, 7), 2, 2);
      p.drawLine(QPointF(12, 3), QPointF(12, 14));
      p.drawPolyline(QPolygonF({{8.5, 10.5}, {12, 14}, {15.5, 10.5}}));
      break;
    case IconId::Export:
      p.drawRoundedRect(QRectF(4, 13, 16, 7), 2, 2);
      p.drawLine(QPointF(12, 14), QPointF(12, 3));
      p.drawPolyline(QPolygonF({{8.5, 6.5}, {12, 3}, {15.5, 6.5}}));
      break;
    case IconId::Open:
      p.drawPolyline(QPolygonF({{3, 8}, {3, 19}, {21, 19}, {21, 9}, {11, 9}, {9, 6}, {3, 6}, {3, 8}}));
      break;
    case IconId::Save:
      p.drawRoundedRect(QRectF(4, 4, 16, 16), 2, 2);
      p.drawRect(QRectF(8, 4, 8, 5));
      p.drawRect(QRectF(7, 13, 10, 7));
      break;
    case IconId::Recipe:
      p.drawRoundedRect(QRectF(5, 3.5, 14, 17), 2, 2);
      p.drawLine(QPointF(8, 8.5), QPointF(16, 8.5));
      p.drawLine(QPointF(8, 12), QPointF(16, 12));
      p.drawLine(QPointF(8, 15.5), QPointF(13, 15.5));
      break;
    case IconId::Script:
      p.drawRoundedRect(QRectF(3.5, 4.5, 17, 15), 2, 2);
      p.drawPolyline(QPolygonF({{7, 9.5}, {10, 12}, {7, 14.5}}));
      p.drawLine(QPointF(12, 14.5), QPointF(16.5, 14.5));
      break;
    case IconId::RunAll:
    case IconId::Play: {
      QPolygonF tri({{7, 5}, {19, 12}, {7, 19}});
      p.setBrush(color);
      p.drawPolygon(tri);
      break;
    }
    case IconId::Heal:
      p.drawRoundedRect(QRectF(4, 4, 16, 16), 4, 4);
      p.drawLine(QPointF(12, 8), QPointF(12, 16));
      p.drawLine(QPointF(8, 12), QPointF(16, 12));
      break;
    case IconId::Imprint:
      p.drawRoundedRect(QRectF(3.5, 6, 10, 10), 1.5, 1.5);
      p.drawRoundedRect(QRectF(10.5, 8, 10, 10), 1.5, 1.5);
      break;
    case IconId::Materials:
      p.drawEllipse(QPointF(9, 10), 5, 5);
      p.drawEllipse(QPointF(15, 10), 5, 5);
      p.drawEllipse(QPointF(12, 15), 5, 5);
      break;
    case IconId::Boundary:
      p.drawLine(QPointF(5, 4), QPointF(5, 20));
      p.drawPolyline(QPolygonF({{17, 6}, {9, 12}, {17, 18}}));
      p.drawPolyline(QPolygonF({{14, 15}, {17, 18}, {13.5, 18.5}}));
      break;
    case IconId::Graveyard:
      p.drawRect(QRectF(3, 3, 18, 18));
      p.drawRect(QRectF(7, 7, 10, 10));
      break;
    case IconId::Facet: {
      QPolygonF hex({{12, 3}, {20, 7.5}, {20, 16.5}, {12, 21}, {4, 16.5}, {4, 7.5}});
      p.drawPolygon(hex);
      p.drawLine(QPointF(12, 3), QPointF(12, 21));
      p.drawLine(QPointF(4, 7.5), QPointF(20, 16.5));
      p.drawLine(QPointF(20, 7.5), QPointF(4, 16.5));
      break;
    }
    case IconId::Verify:
      p.drawEllipse(QPointF(12, 12), 8.5, 8.5);
      p.drawPolyline(QPolygonF({{8.2, 12.2}, {11, 15}, {16.2, 9.2}}));
      break;
    case IconId::PickVolume:
      p.setBrush(fill_subtle);
      draw_cube_outline(p);
      break;
    case IconId::PickSurface: {
      draw_cube_outline(p);
      p.setBrush(color);
      p.drawPolygon(QPolygonF({{20, 8}, {12, 12.5}, {12, 20.5}, {20, 16}}));
      break;
    }
    case IconId::Measure:
      p.drawLine(QPointF(4, 18), QPointF(20, 6));
      p.drawLine(QPointF(4, 14), QPointF(7, 18));
      p.drawLine(QPointF(9, 11), QPointF(11.5, 14));
      p.drawLine(QPointF(14, 7.5), QPointF(16.5, 10.5));
      break;
    case IconId::Shaded:
      p.setBrush(fill_subtle);
      p.drawEllipse(QPointF(12, 12), 8, 8);
      break;
    case IconId::Wireframe:
      p.drawRect(QRectF(4, 7, 11, 11));
      p.drawRect(QRectF(9, 4, 11, 11));
      p.drawLine(QPointF(4, 7), QPointF(9, 4));
      p.drawLine(QPointF(15, 7), QPointF(20, 4));
      p.drawLine(QPointF(15, 18), QPointF(20, 15));
      p.drawLine(QPointF(4, 18), QPointF(9, 15));
      break;
    case IconId::XRay:
      p.drawEllipse(QPointF(12, 12), 8.5, 5.5);
      p.drawEllipse(QPointF(12, 12), 2.5, 2.5);
      break;
    case IconId::FitView:
      p.drawPolyline(QPolygonF({{4, 9}, {4, 4}, {9, 4}}));
      p.drawPolyline(QPolygonF({{15, 4}, {20, 4}, {20, 9}}));
      p.drawPolyline(QPolygonF({{20, 15}, {20, 20}, {15, 20}}));
      p.drawPolyline(QPolygonF({{9, 20}, {4, 20}, {4, 15}}));
      p.drawRect(QRectF(9, 9, 6, 6));
      break;
    case IconId::ViewIso:
      draw_cube_outline(p);
      break;
    case IconId::ViewFront:
      draw_cube_outline(p);
      p.setBrush(fill_subtle);
      p.drawPolygon(QPolygonF({{4, 8}, {12, 12.5}, {12, 20.5}, {4, 16}}));
      break;
    case IconId::ViewRight:
      draw_cube_outline(p);
      p.setBrush(fill_subtle);
      p.drawPolygon(QPolygonF({{20, 8}, {12, 12.5}, {12, 20.5}, {20, 16}}));
      break;
    case IconId::ViewTop:
      draw_cube_outline(p);
      p.setBrush(fill_subtle);
      p.drawPolygon(QPolygonF({{12, 3.5}, {20, 8}, {12, 12.5}, {4, 8}}));
      break;
    case IconId::Grid:
      p.drawRect(QRectF(4, 4, 16, 16));
      p.drawLine(QPointF(9.3, 4), QPointF(9.3, 20));
      p.drawLine(QPointF(14.6, 4), QPointF(14.6, 20));
      p.drawLine(QPointF(4, 9.3), QPointF(20, 9.3));
      p.drawLine(QPointF(4, 14.6), QPointF(20, 14.6));
      break;
    case IconId::Ortho:
      p.drawRect(QRectF(5, 5, 14, 14));
      p.drawLine(QPointF(5, 12), QPointF(19, 12));
      p.drawLine(QPointF(12, 5), QPointF(12, 19));
      break;
    case IconId::ClipPlane:
      draw_cube_outline(p);
      p.drawLine(QPointF(3, 12), QPointF(21, 12));
      break;
    case IconId::EyeOn:
      p.drawEllipse(QPointF(12, 12), 8, 5);
      p.setBrush(color);
      p.drawEllipse(QPointF(12, 12), 2.2, 2.2);
      break;
    case IconId::EyeOff:
      p.drawEllipse(QPointF(12, 12), 8, 5);
      p.drawLine(QPointF(4, 20), QPointF(20, 4));
      break;
    case IconId::ThemeToggle:
      p.drawEllipse(QPointF(12, 12), 7.5, 7.5);
      p.setBrush(color);
      p.drawChord(QRectF(4.5, 4.5, 15, 15), 90 * 16, 180 * 16);
      break;
    case IconId::Cancel:
      p.drawLine(QPointF(6, 6), QPointF(18, 18));
      p.drawLine(QPointF(18, 6), QPointF(6, 18));
      break;
    case IconId::Trash:
      p.drawLine(QPointF(5, 7), QPointF(19, 7));
      p.drawRoundedRect(QRectF(7, 7, 10, 13), 1.5, 1.5);
      p.drawLine(QPointF(9.5, 4.5), QPointF(14.5, 4.5));
      break;
    case IconId::Eraser:
      p.drawPolygon(QPolygonF({{5, 16}, {13, 6}, {19, 11}, {11, 20}, {5, 19}}));
      p.drawLine(QPointF(11, 20), QPointF(20, 20));
      break;
  }

  QIcon out(pm);
  cache.insert(key, out);
  return out;
}

}  // namespace cad2dagmc::gui
