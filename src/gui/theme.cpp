// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/theme.hpp"

namespace cad2dagmc::gui {

QColor icon_color_for_theme(ThemeMode mode) {
  return (mode == ThemeMode::Light) ? QColor("#1E293B") : QColor("#E2E8F0");
}

QString build_stylesheet(ThemeMode mode) {
  const bool light = (mode == ThemeMode::Light);
  const QString bg_base = light ? "#F3F5F8" : "#1C1F26";
  const QString bg_surf = light ? "#FFFFFF" : "#252A34";
  const QString bg_elev = light ? "#EAEEF4" : "#2F3542";
  const QString border  = light ? "#D5DCE5" : "#343B48";
  const QString text    = light ? "#1A202C" : "#E6EAF2";
  const QString muted   = light ? "#5E6B7E" : "#8E97A8";
  const QString accent  = light ? "#2563EB" : "#3B82F6";
  const QString acc_hov = light ? "#1D4ED8" : "#2563EB";

  return QString(R"(
    QMainWindow, QWidget {
      background-color: %1;
      color: %5;
      font-size: 13px;
    }
    QMenuBar {
      background-color: %2;
      border-bottom: 1px solid %4;
      padding: 2px 6px;
    }
    QMenuBar::item:selected {
      background-color: %3;
      border-radius: 4px;
    }
    QMenu {
      background-color: %2;
      border: 1px solid %4;
      padding: 4px;
    }
    QMenu::item {
      padding: 5px 20px;
      border-radius: 4px;
    }
    QMenu::item:selected {
      background-color: %7;
      color: #FFFFFF;
    }
    QToolBar {
      background-color: %2;
      border-bottom: 1px solid %4;
      spacing: 4px;
      padding: 4px 8px;
    }
    QToolButton {
      background-color: transparent;
      border: 1px solid transparent;
      border-radius: 5px;
      padding: 4px 8px;
      color: %5;
      font-weight: 500;
    }
    QToolButton:hover {
      background-color: %3;
      border-color: %4;
    }
    QToolButton:checked {
      background-color: %7;
      color: #FFFFFF;
    }
    QDockWidget {
      font-weight: 600;
      titlebar-close-icon: none;
    }
    QDockWidget::title {
      background-color: %3;
      border: 1px solid %4;
      padding: 5px 8px;
      text-align: left;
    }
    QGroupBox {
      background-color: %2;
      border: 1px solid %4;
      border-radius: 6px;
      margin-top: 10px;
      padding: 10px 8px 8px 8px;
      font-weight: 600;
    }
    QGroupBox::title {
      subcontrol-origin: margin;
      left: 10px;
      padding: 0 4px;
    }
    QLineEdit, QDoubleSpinBox, QSpinBox, QComboBox, QPlainTextEdit, QTreeWidget {
      background-color: %2;
      border: 1px solid %4;
      border-radius: 4px;
      padding: 4px 6px;
      color: %5;
    }
    QLineEdit:focus, QDoubleSpinBox:focus, QSpinBox:focus, QComboBox:focus {
      border-color: %7;
    }
    QPushButton {
      background-color: %3;
      border: 1px solid %4;
      border-radius: 5px;
      padding: 5px 12px;
      color: %5;
      font-weight: 500;
    }
    QPushButton:hover {
      background-color: %7;
      border-color: %7;
      color: #FFFFFF;
    }
    QPushButton[primary="true"] {
      background-color: %7;
      border-color: %7;
      color: #FFFFFF;
      font-weight: 600;
    }
    QPushButton[primary="true"]:hover {
      background-color: %8;
    }
    QTabWidget::pane {
      border: 1px solid %4;
      background-color: %2;
    }
    QTabBar::tab {
      background-color: %3;
      border: 1px solid %4;
      padding: 5px 14px;
      margin-right: 2px;
      border-top-left-radius: 4px;
      border-top-right-radius: 4px;
      color: %6;
      font-weight: 500;
    }
    QTabBar::tab:selected {
      background-color: %2;
      color: %5;
      font-weight: 600;
      border-bottom-color: %2;
    }
    QHeaderView::section {
      background-color: %3;
      border: none;
      border-bottom: 1px solid %4;
      padding: 4px 6px;
      font-weight: 600;
      color: %6;
    }
    QStatusBar {
      background-color: %2;
      border-top: 1px solid %4;
      color: %6;
    }
    QProgressBar {
      border: 1px solid %4;
      border-radius: 4px;
      background-color: %3;
      text-align: center;
      height: 16px;
    }
    QProgressBar::chunk {
      background-color: %7;
      border-radius: 3px;
    }
  )")
      .arg(bg_base, bg_surf, bg_elev, border, text, muted, accent, acc_hov);
}

}  // namespace cad2dagmc::gui
