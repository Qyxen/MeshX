// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QComboBox>
#include <QFrame>
#include <QSlider>
#include <QToolButton>

#include "cad2dagmc/gui/ui_components.hpp"

namespace cad2dagmc::gui {

// Compact floating HUD anchored at the top-center of the 3D viewport.
class ViewportHud : public QFrame {
  Q_OBJECT
 public:
  explicit ViewportHud(QWidget* parent = nullptr);

  void set_dark_theme(bool dark);
  void set_render_index(int idx);
  void set_color_by_index(int idx);
  void set_clip_state(int axis_idx, int slider_val);
  void set_grid_checked(bool on);
  void set_ortho_checked(bool on);

 signals:
  void render_mode_changed(int index);
  void color_by_changed(int index);
  void clip_changed(int axis_index, float normalized_pos);
  void grid_toggled(bool enabled);
  void ortho_toggled(bool enabled);

 private:
  SegmentedControl* render_seg_ = nullptr;
  QComboBox* color_combo_ = nullptr;
  QComboBox* clip_combo_ = nullptr;
  QSlider* clip_slider_ = nullptr;
  QToolButton* grid_btn_ = nullptr;
  QToolButton* ortho_btn_ = nullptr;
};

}  // namespace cad2dagmc::gui
