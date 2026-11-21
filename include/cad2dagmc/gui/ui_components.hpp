// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QButtonGroup>
#include <QDockWidget>
#include <QFrame>
#include <QLabel>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QWidget>

namespace cad2dagmc::gui {

// Status chip with icon prefix + label + semantic role (never color-only — GUI-1.4).
class Badge : public QLabel {
  Q_OBJECT
 public:
  explicit Badge(const QString& text = QString(),
                 const char* role = "muted",
                 QWidget* parent = nullptr);
  void set_status(const QString& text, const char* role);
};

// Compact pill button group replacing dropdowns in the Viewport HUD (GUI-1.4).
class SegmentedControl : public QFrame {
  Q_OBJECT
 public:
  explicit SegmentedControl(const QStringList& labels, QWidget* parent = nullptr);
  void set_current_index(int index);
  int current_index() const;

 signals:
  void current_index_changed(int index);

 private:
  QButtonGroup* group_ = nullptr;
};

// Custom dock title bar with title, collapse chevron, and close toggle (GUI-1.5).
class DockTitleBar : public QFrame {
  Q_OBJECT
 public:
  explicit DockTitleBar(const QString& title, QDockWidget* dock);
};

// Non-blocking floating notification banner in the top-right of the workspace (GUI-1.4).
class Toast : public QFrame {
  Q_OBJECT
 public:
  explicit Toast(QWidget* parent = nullptr);
  void show_message(const QString& text, bool is_error = false, int timeout_ms = 3500);

 private:
  QLabel* label_ = nullptr;
  QTimer* timer_ = nullptr;
};

}  // namespace cad2dagmc::gui
