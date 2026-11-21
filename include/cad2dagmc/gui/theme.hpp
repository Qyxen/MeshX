// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QColor>
#include <QString>

namespace cad2dagmc::gui {

enum class ThemeMode {
  Light,  // Default engineering theme
  Dark,
};

QString build_stylesheet(ThemeMode mode);
QColor icon_color_for_theme(ThemeMode mode);

}  // namespace cad2dagmc::gui
