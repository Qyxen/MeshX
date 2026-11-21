// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QButtonGroup>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include "cad2dagmc/gui/ui_components.hpp"

namespace cad2dagmc::gui {

// Compact floating HUD anchored at the top-center of the 3D viewport (GUI-4.5, GUI-4.6).
class ViewportHud : public QFrame {
  Q_OBJECT
 public:
  explicit ViewportHud(QWidget* parent = nullptr);

  void set_dark_theme(bool dark);
  void set_render_index(int idx);
  void set_color_by_index(int idx);
  void set_clip_state(int axis_idx, int slider_val, double world_coord_cm = 0.0);
  void set_grid_checked(bool on);
  void set_ortho_checked(bool on);

 signals:
  void render_mode_changed(int index);
  void color_by_changed(int index);
  void clip_changed(int axis_index, float normalized_pos);
  void clip_flipped();
  void grid_toggled(bool enabled);
  void ortho_toggled(bool enabled);

 private:
  SegmentedControl* render_seg_ = nullptr;
  QComboBox* color_combo_ = nullptr;
  QComboBox* clip_combo_ = nullptr;
  QWidget* clip_row_ = nullptr;
  QSlider* clip_slider_ = nullptr;
  QLabel* clip_coord_lbl_ = nullptr;
  QToolButton* clip_flip_btn_ = nullptr;
  QToolButton* grid_btn_ = nullptr;
  QToolButton* ortho_btn_ = nullptr;
};

// Icon-only vertical toolbar docked on the left edge of the 3D viewport (GUI-4.5).
class ViewportLeftToolbar : public QFrame {
  Q_OBJECT
 public:
  explicit ViewportLeftToolbar(QWidget* parent = nullptr);

  void set_dark_theme(bool dark);
  void set_pick_mode(int mode);

 signals:
  void pick_mode_requested(int mode);
  void fit_requested();
  void view_iso_requested();
  void view_front_requested();
  void view_right_requested();
  void view_top_requested();
  void screenshot_requested();

 private:
  QButtonGroup* pick_grp_ = nullptr;
  QList<QToolButton*> buttons_;
};

// Interactive Welcome Overlay shown in the center of the viewport when no model is loaded (GUI-4.8).
class WelcomeOverlay : public QFrame {
  Q_OBJECT
 public:
  explicit WelcomeOverlay(QWidget* parent = nullptr);

  void set_dark_theme(bool dark);
  void refresh_recent_files();

 signals:
  void import_clicked();
  void open_project_clicked();
  void recent_file_clicked(const QString& path);

 private:
  QVBoxLayout* recent_lay_ = nullptr;
};

}  // namespace cad2dagmc::gui
