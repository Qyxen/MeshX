// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QSlider>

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
  QComboBox* render_combo_ = nullptr;
  QComboBox* color_combo_ = nullptr;
  QComboBox* clip_combo_ = nullptr;
  QSlider* clip_slider_ = nullptr;
  QCheckBox* grid_cb_ = nullptr;
  QCheckBox* ortho_cb_ = nullptr;
};

}  // namespace cad2dagmc::gui
