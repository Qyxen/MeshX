// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QButtonGroup>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QLabel>
#include <QSlider>
#include <QToolButton>

namespace meshx::gui {

// Compact floating section-clip scrubber shown at top-center only when clipping is active.
class ViewportHud : public QFrame {
  Q_OBJECT
 public:
  explicit ViewportHud(QWidget* parent = nullptr);

  void set_dark_theme(bool dark);
  void set_clip_state(int axis_idx, int slider_val, double world_coord_cm,
                      double min_coord_cm, double max_coord_cm, bool flipped);

 signals:
  void clip_axis_selected(int axis_idx);
  void clip_pos_changed(float normalized_pos);
  void clip_flipped();
  void clip_closed();

 private:
  QComboBox* clip_axis_cb_ = nullptr;
  QSlider* clip_slider_ = nullptr;
  QDoubleSpinBox* clip_coord_sb_ = nullptr;
  QToolButton* clip_flip_btn_ = nullptr;
  QToolButton* clip_close_btn_ = nullptr;
  double clip_min_cm_ = 0.0;
  double clip_max_cm_ = 1.0;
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
  int active_pick_id_ = 0;
  QList<QToolButton*> buttons_;
};

}  // namespace meshx::gui
