// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/viewport_hud.hpp"

#include <QHBoxLayout>
#include <QLabel>

namespace cad2dagmc::gui {

ViewportHud::ViewportHud(QWidget* parent) : QFrame(parent) {
  setObjectName("ViewportHud");
  auto* lay = new QHBoxLayout(this);
  lay->setContentsMargins(8, 4, 8, 4);
  lay->setSpacing(6);

  render_combo_ = new QComboBox(this);
  render_combo_->addItems({"Shaded + Edges", "Shaded", "Wireframe", "X-Ray"});
  render_combo_->setToolTip("Display mode (W = Wireframe, X = X-Ray)");

  color_combo_ = new QComboBox(this);
  color_combo_->addItems({"Color: Volume", "Color: Material", "Color: Status", "Color: BC"});
  color_combo_->setToolTip("Color triangles by volume, material, watertight status, or BC");

  clip_combo_ = new QComboBox(this);
  clip_combo_->addItems({"Clip: Off", "Clip: X", "Clip: Y", "Clip: Z"});
  clip_combo_->setToolTip("Interactive section/clipping plane");

  clip_slider_ = new QSlider(Qt::Horizontal, this);
  clip_slider_->setRange(0, 100);
  clip_slider_->setValue(50);
  clip_slider_->setFixedWidth(90);
  clip_slider_->setVisible(false);

  grid_cb_ = new QCheckBox("Grid", this);
  grid_cb_->setChecked(true);
  grid_cb_->setToolTip("Toggle ground reference grid (G)");

  ortho_cb_ = new QCheckBox("Ortho", this);
  ortho_cb_->setChecked(false);
  ortho_cb_->setToolTip("Toggle orthographic projection (5)");

  lay->addWidget(render_combo_);
  lay->addWidget(color_combo_);
  lay->addWidget(clip_combo_);
  lay->addWidget(clip_slider_);
  lay->addWidget(grid_cb_);
  lay->addWidget(ortho_cb_);

  connect(render_combo_, &QComboBox::currentIndexChanged, this,
          &ViewportHud::render_mode_changed);
  connect(color_combo_, &QComboBox::currentIndexChanged, this,
          &ViewportHud::color_by_changed);
  connect(clip_combo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
    clip_slider_->setVisible(idx != 0);
    adjustSize();
    emit clip_changed(idx, clip_slider_->value() / 100.0f);
  });
  connect(clip_slider_, &QSlider::valueChanged, this, [this](int val) {
    emit clip_changed(clip_combo_->currentIndex(), val / 100.0f);
  });
  connect(grid_cb_, &QCheckBox::toggled, this, &ViewportHud::grid_toggled);
  connect(ortho_cb_, &QCheckBox::toggled, this, &ViewportHud::ortho_toggled);

  set_dark_theme(false);
  adjustSize();
}

void ViewportHud::set_dark_theme(bool dark) {
  if (dark) {
    setStyleSheet(
        "QFrame#ViewportHud { background-color: rgba(28, 31, 38, 220);"
        " border: 1px solid #353C4A; border-radius: 7px; }"
        "QCheckBox { color: #E6EAF2; font-size: 12px; }");
  } else {
    setStyleSheet(
        "QFrame#ViewportHud { background-color: rgba(255, 255, 255, 232);"
        " border: 1px solid #CBD5E1; border-radius: 7px; }"
        "QCheckBox { color: #1A202C; font-size: 12px; }");
  }
}

void ViewportHud::set_render_index(int idx) {
  render_combo_->blockSignals(true);
  render_combo_->setCurrentIndex(idx);
  render_combo_->blockSignals(false);
}

void ViewportHud::set_color_by_index(int idx) {
  color_combo_->blockSignals(true);
  color_combo_->setCurrentIndex(idx);
  color_combo_->blockSignals(false);
}

void ViewportHud::set_clip_state(int axis_idx, int slider_val) {
  clip_combo_->blockSignals(true);
  clip_slider_->blockSignals(true);
  clip_combo_->setCurrentIndex(axis_idx);
  clip_slider_->setValue(slider_val);
  clip_slider_->setVisible(axis_idx != 0);
  clip_combo_->blockSignals(false);
  clip_slider_->blockSignals(false);
  adjustSize();
}

void ViewportHud::set_grid_checked(bool on) {
  grid_cb_->blockSignals(true);
  grid_cb_->setChecked(on);
  grid_cb_->blockSignals(false);
}

void ViewportHud::set_ortho_checked(bool on) {
  ortho_cb_->blockSignals(true);
  ortho_cb_->setChecked(on);
  ortho_cb_->blockSignals(false);
}

}  // namespace cad2dagmc::gui
