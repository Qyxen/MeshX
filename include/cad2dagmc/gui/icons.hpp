// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QColor>
#include <QIcon>

namespace cad2dagmc::gui {

enum class IconId {
  AppLogo,
  Import,
  Heal,
  Imprint,
  Materials,
  Graveyard,
  Facet,
  Verify,
  Export,
  RunAll,
  FitView,
  Wireframe,
  XRay,
  ThemeToggle,
  Play,
  Cancel,
  Save,
  Open,
};

// Render a crisp, HiDPI custom vector icon in the requested stroke color.
QIcon make_icon(IconId id, const QColor& color, int size = 20);

}  // namespace cad2dagmc::gui
