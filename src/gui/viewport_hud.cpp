// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/viewport_hud.hpp"

#include <algorithm>

#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include "meshx/gui/design_tokens.hpp"
#include "meshx/gui/icons.hpp"
#include "meshx/gui/theme.hpp"

namespace meshx::gui {

ViewportHud::ViewportHud(QWidget* parent) : QFrame(parent) {
  setObjectName("ViewportHud");
  auto* clip_lay = new QHBoxLayout(this);
  clip_lay->setContentsMargins(10, 5, 10, 5);
  clip_lay->setSpacing(6);

  auto* section_lbl = new QLabel("Section", this);
  section_lbl->setProperty("role", "muted");
  clip_axis_cb_ = new QComboBox(this);
  clip_axis_cb_->setObjectName("clipAxis");
  clip_axis_cb_->addItem("XY", 3);
  clip_axis_cb_->addItem("YZ", 1);
  clip_axis_cb_->addItem("ZX", 2);
  clip_axis_cb_->addItem("View", 4);
  clip_axis_cb_->setToolTip("Choose the section plane orientation");
  clip_axis_cb_->setAccessibleName("Section plane orientation");
  clip_axis_cb_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  clip_axis_cb_->setMinimumContentsLength(4);

  clip_slider_ = new QSlider(Qt::Horizontal, this);
  clip_slider_->setObjectName("clipPosition");
  clip_slider_->setRange(0, 1000);
  clip_slider_->setValue(500);
  clip_slider_->setTracking(true);
  clip_slider_->setMinimumWidth(130);
  clip_slider_->setToolTip("Drag the section plane; hold Alt and drag in the viewport for direct manipulation");
  clip_slider_->setAccessibleName("Section plane position");

  clip_coord_sb_ = new QDoubleSpinBox(this);
  clip_coord_sb_->setObjectName("clipCoordinate");
  clip_coord_sb_->setDecimals(3);
  clip_coord_sb_->setRange(0.0, 1.0);
  clip_coord_sb_->setSingleStep(0.01);
  clip_coord_sb_->setKeyboardTracking(false);
  clip_coord_sb_->setSuffix(" cm");
  clip_coord_sb_->setFixedWidth(104);
  clip_coord_sb_->setToolTip("Type the section plane position in centimeters");
  clip_coord_sb_->setAccessibleName("Section plane position in centimeters");

  clip_flip_btn_ = new QToolButton(this);
  clip_flip_btn_->setObjectName("clipFlip");
  clip_flip_btn_->setText("Flip");
  clip_flip_btn_->setCheckable(true);
  clip_flip_btn_->setToolTip("Reverse which side of the section plane is kept");
  clip_flip_btn_->setAccessibleName("Reverse kept section side");
  clip_close_btn_ = new QToolButton(this);
  clip_close_btn_->setObjectName("clipOff");
  clip_close_btn_->setText("Off");
  clip_close_btn_->setToolTip("Disable section clipping");
  clip_close_btn_->setAccessibleName("Disable section clipping");

  clip_lay->addWidget(section_lbl);
  clip_lay->addWidget(clip_axis_cb_);
  clip_lay->addWidget(clip_slider_, 1);
  clip_lay->addWidget(clip_coord_sb_);
  clip_lay->addWidget(clip_flip_btn_);
  clip_lay->addWidget(clip_close_btn_);

  connect(clip_axis_cb_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
    if (idx >= 0) emit clip_axis_selected(clip_axis_cb_->itemData(idx).toInt());
  });
  connect(clip_slider_, &QSlider::valueChanged, this, [this](int val) {
    emit clip_pos_changed(val / 1000.0f);
  });
  connect(clip_coord_sb_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double cm) {
    const double span = clip_max_cm_ - clip_min_cm_;
    if (span <= 0.0) return;
    const float normalized = std::clamp(static_cast<float>((cm - clip_min_cm_) / span), 0.0f, 1.0f);
    emit clip_pos_changed(normalized);
  });
  connect(clip_flip_btn_, &QToolButton::clicked, this, &ViewportHud::clip_flipped);
  connect(clip_close_btn_, &QToolButton::clicked, this, &ViewportHud::clip_closed);

  set_dark_theme(false);
  setVisible(false);
  adjustSize();
}

void ViewportHud::set_dark_theme(bool dark) {
  const Tokens& t = tokens_for(dark ? ThemeMode::Dark : ThemeMode::Light);
  setStyleSheet(QString("QFrame#ViewportHud { background-color: %1;"
                        " border: 1px solid %2; border-radius: 6px; }")
                    .arg(t.bg_surface, t.border_strong));
}

void ViewportHud::set_clip_state(int axis_idx, int slider_val, double world_coord_cm,
                                 double min_coord_cm, double max_coord_cm, bool flipped) {
  if (axis_idx != 0) {
    const int axis_item = clip_axis_cb_->findData(axis_idx);
    if (axis_item >= 0 && axis_item != clip_axis_cb_->currentIndex()) {
      const QSignalBlocker blocker(clip_axis_cb_);
      clip_axis_cb_->setCurrentIndex(axis_item);
    }
  }
  const double lo = std::min(min_coord_cm, max_coord_cm);
  const double hi = std::max(min_coord_cm, max_coord_cm);
  const bool has_span = (hi - lo) > 1e-9;
  clip_min_cm_ = has_span ? lo : 0.0;
  clip_max_cm_ = has_span ? hi : 0.0;
  {
    const QSignalBlocker slider_blocker(clip_slider_);
    const QSignalBlocker coord_blocker(clip_coord_sb_);
    const QSignalBlocker flip_blocker(clip_flip_btn_);
    clip_slider_->setEnabled(has_span);
    clip_coord_sb_->setEnabled(has_span);
    clip_slider_->setValue(slider_val);
    clip_coord_sb_->setRange(clip_min_cm_, clip_max_cm_);
    clip_coord_sb_->setSingleStep(has_span ? std::max((clip_max_cm_ - clip_min_cm_) / 100.0, 0.001) : 0.001);
    clip_coord_sb_->setValue(has_span ? world_coord_cm : 0.0);
    clip_flip_btn_->setChecked(flipped);
  }
  setVisible(axis_idx != 0);
  adjustSize();
}

ViewportLeftToolbar::ViewportLeftToolbar(QWidget* parent) : QFrame(parent) {
  setObjectName("ViewportHud");
  auto* lay = new QVBoxLayout(this);
  lay->setContentsMargins(4, 6, 4, 6);
  lay->setSpacing(4);

  pick_grp_ = new QButtonGroup(this);
  pick_grp_->setExclusive(true);

  auto add_btn = [&](IconId icon, const QString& tip, int pick_id = -1) {
    auto* b = new QToolButton(this);
    b->setFixedSize(28, 28);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    b->setProperty("icon_id", static_cast<int>(icon));
    if (pick_id >= 0) {
      b->setCheckable(true);
      pick_grp_->addButton(b, pick_id);
    }
    buttons_.append(b);
    lay->addWidget(b);
    return b;
  };

  auto* b_vol = add_btn(IconId::PickVolume, "Pick Volumes (V)", 0);
  add_btn(IconId::PickSurface, "Pick Surfaces (S)", 1);
  add_btn(IconId::PickEdge, "Pick Edges (C)", 7);
  add_btn(IconId::Measure, "Measure Distance (M)", 2);
  add_btn(IconId::PaintBrush, "Paint Refinement Patch (B)", 3);
  add_btn(IconId::Eraser, "Erase Painted Selection (E)", 6);
  add_btn(IconId::Lasso, "Lasso Partial Region (L)", 4);
  add_btn(IconId::ZoneBox, "Place 3D Refinement Zone (Z)", 5);
  b_vol->setChecked(true);

  auto* sep = new QFrame(this);
  sep->setFrameShape(QFrame::HLine);
  lay->addWidget(sep);

  connect(add_btn(IconId::FitView, "Fit View (F)"), &QToolButton::clicked,
          this, &ViewportLeftToolbar::fit_requested);
  connect(add_btn(IconId::ViewIso, "Isometric View"), &QToolButton::clicked,
          this, &ViewportLeftToolbar::view_iso_requested);
  connect(add_btn(IconId::ViewFront, "Front View (+X, 1)"), &QToolButton::clicked,
          this, &ViewportLeftToolbar::view_front_requested);
  connect(add_btn(IconId::ViewRight, "Right View (+Y, 3)"), &QToolButton::clicked,
          this, &ViewportLeftToolbar::view_right_requested);
  connect(add_btn(IconId::ViewTop, "Top View (+Z, 7)"), &QToolButton::clicked,
          this, &ViewportLeftToolbar::view_top_requested);
  connect(add_btn(IconId::Export, "Save Viewport PNG Screenshot"), &QToolButton::clicked,
          this, &ViewportLeftToolbar::screenshot_requested);

  connect(pick_grp_, &QButtonGroup::idClicked, this, [this](int id) {
    if (id >= 3 && id == active_pick_id_) {
      set_pick_mode(0);
      emit pick_mode_requested(0);
      return;
    }
    active_pick_id_ = id;
    emit pick_mode_requested(id);
  });
  set_dark_theme(false);
  adjustSize();
}

void ViewportLeftToolbar::set_dark_theme(bool dark) {
  const ThemeMode mode = dark ? ThemeMode::Dark : ThemeMode::Light;
  const Tokens& t = tokens_for(mode);
  setStyleSheet(QString("QFrame#ViewportHud { background-color: %1;"
                        " border: 1px solid %2; border-radius: 9px; }")
                    .arg(t.bg_surface, t.border_subtle));
  const QColor col = icon_color_for_theme(mode);
  for (QToolButton* b : buttons_) {
    const auto id = static_cast<IconId>(b->property("icon_id").toInt());
    b->setIcon(make_icon(id, col, 18));
  }
}

void ViewportLeftToolbar::set_pick_mode(int mode) {
  active_pick_id_ = mode;
  if (auto* b = pick_grp_->button(mode)) {
    pick_grp_->blockSignals(true);
    b->setChecked(true);
    pick_grp_->blockSignals(false);
  }
}

}  // namespace meshx::gui
