// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/icons.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

namespace cad2dagmc::gui {

QIcon make_icon(IconId id, const QColor& color, int size) {
  constexpr qreal kDpr = 2.0;
  QPixmap pm(static_cast<int>(size * kDpr), static_cast<int>(size * kDpr));
  pm.setDevicePixelRatio(kDpr);
  pm.fill(Qt::transparent);

  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.scale(size / 24.0, size / 24.0);

  QPen pen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  p.setPen(pen);
  p.setBrush(Qt::NoBrush);

  switch (id) {
    case IconId::AppLogo: {
      // Isometric cube with faceted front-right diagonal (CAD -> DAGMC)
      QPolygonF top({{12, 3}, {20, 7.5}, {12, 12}, {4, 7.5}});
      QPolygonF left({{4, 7.5}, {12, 12}, {12, 21}, {4, 16.5}});
      QPolygonF right({{20, 7.5}, {12, 12}, {12, 21}, {20, 16.5}});
      p.setBrush(QColor("#2563EB"));
      p.setPen(QPen(QColor("#1E40AF"), 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(top);
      p.setBrush(QColor("#3B82F6"));
      p.drawPolygon(left);
      p.setBrush(QColor("#10B981"));
      p.drawPolygon(right);
      // Facet triangulation lines on the right face
      p.setPen(QPen(Qt::white, 1.2));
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
    case IconId::RunAll:
    case IconId::Play: {
      QPolygonF tri({{7, 5}, {19, 12}, {7, 19}});
      p.setBrush(color);
      p.drawPolygon(tri);
      break;
    }
    case IconId::FitView:
      p.drawPolyline(QPolygonF({{4, 9}, {4, 4}, {9, 4}}));
      p.drawPolyline(QPolygonF({{15, 4}, {20, 4}, {20, 9}}));
      p.drawPolyline(QPolygonF({{20, 15}, {20, 20}, {15, 20}}));
      p.drawPolyline(QPolygonF({{9, 20}, {4, 20}, {4, 15}}));
      p.drawRect(QRectF(9, 9, 6, 6));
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
    case IconId::ThemeToggle:
      p.drawEllipse(QPointF(12, 12), 7.5, 7.5);
      p.setBrush(color);
      p.drawChord(QRectF(4.5, 4.5, 15, 15), 90 * 16, 180 * 16);
      break;
    case IconId::Cancel:
      p.drawLine(QPointF(6, 6), QPointF(18, 18));
      p.drawLine(QPointF(18, 6), QPointF(6, 18));
      break;
    case IconId::Save:
      p.drawRoundedRect(QRectF(4, 4, 16, 16), 2, 2);
      p.drawRect(QRectF(8, 4, 8, 5));
      p.drawRect(QRectF(7, 13, 10, 7));
      break;
    case IconId::Open:
      p.drawPolyline(QPolygonF({{3, 8}, {3, 19}, {21, 19}, {21, 9}, {11, 9}, {9, 6}, {3, 6}, {3, 8}}));
      break;
  }

  return QIcon(pm);
}

}  // namespace cad2dagmc::gui
