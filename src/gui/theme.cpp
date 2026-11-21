// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/theme.hpp"

namespace cad2dagmc::gui {

QColor icon_color_for_theme(ThemeMode mode) {
  return (mode == ThemeMode::Light) ? QColor("#1E293B") : QColor("#E2E8F0");
}

QString build_stylesheet(ThemeMode mode) {
  const bool light = (mode == ThemeMode::Light);
  const QString bg_base   = light ? "#EEF1F6" : "#161920";
  const QString bg_surf   = light ? "#FFFFFF" : "#1E222B";
  const QString bg_elev   = light ? "#F6F8FB" : "#262B36";
  const QString bg_hover  = light ? "#E6ECF5" : "#303746";
  const QString border    = light ? "#D4DCE7" : "#2E3543";
  const QString text      = light ? "#0F172A" : "#E6EAF2";
  const QString muted     = light ? "#64748B" : "#94A3B8";
  const QString accent    = light ? "#2563EB" : "#60A5FA";
  const QString acc_hov   = light ? "#1D4ED8" : "#3B82F6";
  const QString alt_row   = light ? "#F8FAFC" : "#222732";
  const QString pass_col  = light ? "#059669" : "#34D399";
  const QString warn_col  = light ? "#B45309" : "#FBBF24";
  const QString err_col   = light ? "#DC2626" : "#F87171";

  return QString(R"(
    QMainWindow {
      background-color: %1;
      color: %6;
      font-size: 13px;
    }
    QWidget {
      color: %6;
      font-size: 13px;
    }
    QLabel {
      background: transparent;
      color: %6;
    }
    QLabel[role="muted"] { color: %7; font-size: 11px; }
    QLabel[role="accent"] { color: %8; font-weight: 600; }
    QLabel[role="mono"] { color: %7; font-family: monospace; font-size: 12px; }
    QLabel[role="group"] { color: %7; font-size: 10px; font-weight: 600; }
    QLabel[role="kpi-title"] { color: %7; font-size: 10px; }
    QLabel[role="kpi-val"] { color: %6; font-size: 13px; font-weight: 700; }
    QLabel[role="pass"] { color: %11; font-weight: 700; }
    QLabel[role="warn"] { color: %12; font-weight: 600; }
    QLabel[role="error"] { color: %13; font-weight: 700; }
    QCheckBox {
      background: transparent;
      spacing: 6px;
      color: %6;
    }
    QCheckBox::indicator {
      width: 15px;
      height: 15px;
      border-radius: 4px;
      border: 1px solid %5;
      background-color: %2;
    }
    QCheckBox::indicator:checked {
      background-color: %8;
      border-color: %8;
    }
    QMenuBar {
      background-color: %2;
      border-bottom: 1px solid %5;
      padding: 3px 8px;
      spacing: 2px;
    }
    QMenuBar::item {
      padding: 4px 9px;
      border-radius: 5px;
      background: transparent;
    }
    QMenuBar::item:selected {
      background-color: %4;
    }
    QMenu {
      background-color: %2;
      border: 1px solid %5;
      border-radius: 6px;
      padding: 4px;
    }
    QMenu::item {
      padding: 6px 22px;
      border-radius: 4px;
    }
    QMenu::item:selected {
      background-color: %8;
      color: #FFFFFF;
    }
    QMenu::separator {
      height: 1px;
      background: %5;
      margin: 4px 8px;
    }
    QToolBar {
      background-color: %2;
      border-bottom: 1px solid %5;
      spacing: 6px;
      padding: 5px 10px;
    }
    QToolBar::separator {
      width: 1px;
      background-color: %5;
      margin: 4px 4px;
    }
    QToolButton {
      background-color: %3;
      border: 1px solid %5;
      border-radius: 6px;
      padding: 5px 10px;
      color: %6;
      font-weight: 500;
    }
    QToolButton:hover {
      background-color: %4;
      border-color: %8;
    }
    QToolButton:checked {
      background-color: %8;
      border-color: %8;
      color: #FFFFFF;
    }
    QToolButton[primary="true"] {
      background-color: %8;
      border-color: %8;
      color: #FFFFFF;
      font-weight: 600;
    }
    QToolButton[primary="true"]:hover {
      background-color: %9;
      border-color: %9;
    }
    QDockWidget {
      font-weight: 600;
      font-size: 12px;
    }
    QDockWidget::title {
      background-color: %3;
      border: 1px solid %5;
      border-bottom: 1px solid %5;
      padding: 6px 10px;
      text-align: left;
      color: %7;
      font-weight: 700;
      font-size: 11px;
      letter-spacing: 0.5px;
    }
    QFrame#RibbonGroup {
      background-color: transparent;
      border-right: 1px solid %5;
      padding-right: 4px;
    }
    QTabWidget#RibbonTabs::pane {
      border: none;
      border-bottom: 1px solid %5;
      background-color: %2;
    }
    QFrame#StepCard {
      background-color: %2;
      border: 1px solid %5;
      border-radius: 8px;
    }
    QToolButton#StepCardHeader {
      background-color: %3;
      border: none;
      border-bottom: 1px solid %5;
      border-top-left-radius: 7px;
      border-top-right-radius: 7px;
      padding: 7px 10px;
      text-align: left;
      font-weight: 600;
      font-size: 12px;
      color: %6;
    }
    QToolButton#StepCardHeader:hover {
      background-color: %4;
    }
    QToolButton#StepCardHeader:checked {
      background-color: %3;
      color: %6;
    }
    QWidget#StepCardBody {
      background-color: %2;
      border-bottom-left-radius: 7px;
      border-bottom-right-radius: 7px;
    }
    QGroupBox {
      background-color: %2;
      border: 1px solid %5;
      border-radius: 7px;
      margin-top: 10px;
      padding: 10px 8px 8px 8px;
      font-weight: 600;
    }
    QGroupBox::title {
      subcontrol-origin: margin;
      left: 10px;
      padding: 0 5px;
      color: %7;
      font-size: 11px;
    }
    QLineEdit, QDoubleSpinBox, QSpinBox, QComboBox, QPlainTextEdit, QTreeWidget, QTableWidget, QListWidget {
      background-color: %2;
      border: 1px solid %5;
      border-radius: 5px;
      padding: 4px 7px;
      color: %6;
      selection-background-color: %8;
      selection-color: #FFFFFF;
    }
    QTreeWidget, QTableWidget, QListWidget {
      alternate-background-color: %10;
      gridline-color: %5;
    }
    QLineEdit:focus, QDoubleSpinBox:focus, QSpinBox:focus, QComboBox:focus, QPlainTextEdit:focus {
      border: 1px solid %8;
    }
    QComboBox::drop-down {
      border: none;
      width: 20px;
    }
    QPushButton {
      background-color: %3;
      border: 1px solid %5;
      border-radius: 6px;
      padding: 5px 12px;
      color: %6;
      font-weight: 500;
    }
    QPushButton:hover {
      background-color: %4;
      border-color: %8;
      color: %8;
    }
    QPushButton[primary="true"] {
      background-color: %8;
      border-color: %8;
      color: #FFFFFF;
      font-weight: 600;
    }
    QPushButton[primary="true"]:hover {
      background-color: %9;
      border-color: %9;
      color: #FFFFFF;
    }
    QTabWidget::pane {
      border: 1px solid %5;
      border-radius: 5px;
      background-color: %2;
    }
    QTabBar::tab {
      background-color: %3;
      border: 1px solid %5;
      padding: 6px 14px;
      margin-right: 2px;
      border-top-left-radius: 5px;
      border-top-right-radius: 5px;
      color: %7;
      font-weight: 500;
      font-size: 12px;
    }
    QTabBar::tab:hover {
      background-color: %4;
      color: %6;
    }
    QTabBar::tab:selected {
      background-color: %2;
      color: %8;
      font-weight: 600;
      border-top: 2px solid %8;
      border-bottom-color: %2;
    }
    QHeaderView::section {
      background-color: %3;
      border: none;
      border-right: 1px solid %5;
      border-bottom: 1px solid %5;
      padding: 5px 7px;
      font-weight: 600;
      font-size: 11px;
      color: %7;
    }
    QSplitter::handle {
      background-color: %5;
      height: 2px;
      width: 2px;
    }
    QScrollArea {
      border: none;
      background-color: %1;
    }
    QScrollBar:vertical {
      background: transparent;
      width: 8px;
      margin: 2px;
    }
    QScrollBar::handle:vertical {
      background: %5;
      border-radius: 4px;
      min-height: 24px;
    }
    QScrollBar::handle:vertical:hover {
      background: %7;
    }
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
    QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
      height: 0px;
      width: 0px;
    }
    QScrollBar:horizontal {
      background: transparent;
      height: 8px;
      margin: 2px;
    }
    QScrollBar::handle:horizontal {
      background: %5;
      border-radius: 4px;
      min-width: 24px;
    }
    QStatusBar {
      background-color: %2;
      border-top: 1px solid %5;
      color: %7;
      font-size: 12px;
    }
    QProgressBar {
      border: 1px solid %5;
      border-radius: 5px;
      background-color: %3;
      text-align: center;
      height: 16px;
      font-size: 11px;
    }
    QProgressBar::chunk {
      background-color: %8;
      border-radius: 4px;
    }
  )")
      .arg(bg_base, bg_surf, bg_elev, bg_hover, border, text, muted, accent, acc_hov, alt_row)
      .arg(pass_col, warn_col, err_col);
}

}  // namespace cad2dagmc::gui
