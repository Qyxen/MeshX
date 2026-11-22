// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QColor>
#include <QPalette>
#include <QString>

#include "meshx/gui/design_tokens.hpp"

namespace meshx::gui {

QString build_stylesheet(ThemeMode mode);
QPalette build_palette(ThemeMode mode);
QColor icon_color_for_theme(ThemeMode mode);
void apply_application_theme(ThemeMode mode);

}  // namespace meshx::gui
