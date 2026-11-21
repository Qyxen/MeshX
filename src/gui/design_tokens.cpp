// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/design_tokens.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace cad2dagmc::gui {
namespace {

ThemeMode g_active_mode = ThemeMode::Light;

double srgb_channel_lum(double c) {
  return (c <= 0.03928) ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}

double relative_luminance(const QColor& col) {
  const double r = srgb_channel_lum(col.redF());
  const double g = srgb_channel_lum(col.greenF());
  const double b = srgb_channel_lum(col.blueF());
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

}  // namespace

const Tokens& light_tokens() {
  static const Tokens kLight = {
      "#EEF1F6",  // bg_base
      "#FFFFFF",  // bg_surface
      "#F3F6FA",  // bg_elevated
      "#E5EBF3",  // bg_hover
      "#D8E1EE",  // bg_pressed
      "#F8FAFC",  // alt_row
      "#D0D9E6",  // border_subtle
      "#94A3B8",  // border_strong
      "#2563EB",  // focus_ring
      "#0F172A",  // text_primary   (17.9:1 on bg_surface)
      "#475569",  // text_muted     (7.5:1 on bg_surface, 6.4:1 on bg_base)
      "#94A3B8",  // text_disabled
      "#FFFFFF",  // text_on_accent
      "#1D4ED8",  // accent_primary (6.7:1 on bg_surface)
      "#1E40AF",  // accent_hover
      "#DBEAFE",  // accent_subtle
      "#047857",  // status_pass    (5.5:1 on bg_surface)
      "#B45309",  // status_warn    (5.0:1 on bg_surface)
      "#B91C1C",  // status_error   (6.5:1 on bg_surface)
      "#0E7490",  // status_bc      (5.4:1 on bg_surface)
      "#1D4ED8",  // status_info
      QColor(255, 255, 255, 238),
      QColor(148, 163, 184, 220),
      QColor(255, 255, 255, 232),
      QColor(255, 255, 255, 222),
      QColor(15, 23, 42, 235),
      QColor(248, 250, 252),
      QColor(220, 38, 38),
      QColor(22, 163, 74),
      QColor(37, 99, 235),
      QColor(100, 116, 139),
      Rgb{0.92f, 0.93f, 0.95f},  // viewport_bottom (Cubit-style high-contrast studio horizon)
      Rgb{0.18f, 0.20f, 0.24f},  // viewport_top    (Cubit-style dark zenith)
      Rgb{0.72f, 0.76f, 0.82f},
      Rgb{0.56f, 0.62f, 0.70f},
      Rgb{0.18f, 0.22f, 0.28f},
  };
  return kLight;
}

const Tokens& dark_tokens() {
  static const Tokens kDark = {
      "#151821",  // bg_base
      "#1C202B",  // bg_surface
      "#242937",  // bg_elevated
      "#2E3546",  // bg_hover
      "#384056",  // bg_pressed
      "#202532",  // alt_row
      "#323A4C",  // border_subtle
      "#64748B",  // border_strong
      "#60A5FA",  // focus_ring
      "#F1F5F9",  // text_primary   (14.5:1 on bg_surface)
      "#94A3B8",  // text_muted     (5.9:1 on bg_surface, 6.7:1 on bg_base)
      "#64748B",  // text_disabled
      "#FFFFFF",  // text_on_accent
      "#2563EB",  // accent_primary (button fill with white text = 5.2:1)
      "#3B82F6",  // accent_hover
      "#1E3A8A",  // accent_subtle
      "#34D399",  // status_pass    (8.6:1 on bg_surface)
      "#FBBF24",  // status_warn    (9.8:1 on bg_surface)
      "#F87171",  // status_error   (5.9:1 on bg_surface)
      "#38BDF8",  // status_bc      (7.8:1 on bg_surface)
      "#60A5FA",  // status_info    (6.3:1 on bg_surface)
      QColor(24, 28, 36, 228),
      QColor(54, 62, 78, 230),
      QColor(24, 28, 36, 218),
      QColor(30, 35, 45, 220),
      QColor(30, 41, 59, 240),
      QColor(248, 250, 252),
      QColor(248, 113, 113),
      QColor(74, 222, 128),
      QColor(96, 165, 250),
      QColor(148, 163, 184),
      Rgb{0.086f, 0.098f, 0.118f},
      Rgb{0.129f, 0.153f, 0.200f},
      Rgb{0.22f, 0.25f, 0.31f},
      Rgb{0.34f, 0.38f, 0.46f},
      Rgb{0.10f, 0.12f, 0.16f},
  };
  return kDark;
}

const Tokens& tokens_for(ThemeMode mode) {
  return (mode == ThemeMode::Dark) ? dark_tokens() : light_tokens();
}

const Tokens& active_tokens() {
  return tokens_for(g_active_mode);
}

ThemeMode active_theme_mode() {
  return g_active_mode;
}

void set_active_theme_mode(ThemeMode mode) {
  g_active_mode = mode;
}

QColor material_swatch_color(std::size_t index) {
  static const std::array<QColor, 10> kSwatches = {{
      QColor(69, 138, 209),
      QColor(219, 133, 61),
      QColor(79, 179, 117),
      QColor(199, 92, 107),
      QColor(148, 115, 204),
      QColor(209, 184, 71),
      QColor(61, 181, 186),
      QColor(189, 122, 168),
      QColor(117, 166, 87),
      QColor(107, 135, 194),
  }};
  return kSwatches[index % kSwatches.size()];
}

double wcag_contrast_ratio(const QColor& a, const QColor& b) {
  const double la = relative_luminance(a);
  const double lb = relative_luminance(b);
  const double hi = std::max(la, lb);
  const double lo = std::min(la, lb);
  return (hi + 0.05) / (lo + 0.05);
}

}  // namespace cad2dagmc::gui
