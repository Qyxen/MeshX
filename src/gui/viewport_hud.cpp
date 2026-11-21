// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/viewport_hud.hpp"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QSettings>
#include <QVBoxLayout>

#include "cad2dagmc/gui/design_tokens.hpp"
#include "cad2dagmc/gui/icons.hpp"
#include "cad2dagmc/gui/theme.hpp"

namespace cad2dagmc::gui {

ViewportHud::ViewportHud(QWidget* parent) : QFrame(parent) {
  setObjectName("ViewportHud");
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(6, 4, 6, 4);
  root->setSpacing(4);
  auto* lay = new QHBoxLayout();
  lay->setContentsMargins(0, 0, 0, 0);
  lay->setSpacing(4);

  render_seg_ = new SegmentedControl({"Edges", "Shaded", "Wire", "X-Ray"}, this);
  render_seg_->setToolTip("Display mode (W = Wireframe, X = X-Ray)");

  color_combo_ = new QComboBox(this);
  color_combo_->addItems({"Color: Vol", "Color: Mat", "Color: Status",
                          "Color: BC", "Color: CAD", "Color: Quality"});
  color_combo_->setToolTip("Color triangles by volume, material, status, BC, CAD color, or quality/overlap heatmap");
  color_combo_->setFixedHeight(24);

  clip_combo_ = new QComboBox(this);
  clip_combo_->addItems({"Clip: Off", "Clip: X", "Clip: Y", "Clip: Z", "Clip: View"});
  clip_combo_->setToolTip("Dynamic section clipping: drag 3D gizmo border, Alt+Drag, Alt+Wheel, or scrub slider");
  clip_combo_->setFixedHeight(24);

  grid_btn_ = new QToolButton(this);
  grid_btn_->setText("Grid");
  grid_btn_->setCheckable(true);
  grid_btn_->setChecked(true);
  grid_btn_->setFixedHeight(24);
  grid_btn_->setToolTip("Toggle ground reference grid (G)");

  ortho_btn_ = new QToolButton(this);
  ortho_btn_->setText("Ortho");
  ortho_btn_->setCheckable(true);
  ortho_btn_->setChecked(false);
  ortho_btn_->setFixedHeight(24);
  ortho_btn_->setToolTip("Toggle orthographic projection (5)");

  lay->addWidget(render_seg_);
  lay->addWidget(color_combo_);
  lay->addWidget(clip_combo_);
  lay->addWidget(grid_btn_);
  lay->addWidget(ortho_btn_);
  root->addLayout(lay);

  clip_row_ = new QWidget(this);
  auto* clip_lay = new QHBoxLayout(clip_row_);
  clip_lay->setContentsMargins(2, 0, 2, 0);
  clip_lay->setSpacing(8);
  auto* clip_lbl = new QLabel("Section:", clip_row_);
  clip_lbl->setProperty("role", "muted");
  clip_slider_ = new QSlider(Qt::Horizontal, clip_row_);
  clip_slider_->setRange(0, 1000);
  clip_slider_->setValue(500);
  clip_slider_->setTracking(true);
  clip_slider_->setMinimumWidth(160);
  clip_coord_lbl_ = new QLabel("0.00 cm", clip_row_);
  clip_coord_lbl_->setProperty("role", "mono");
  clip_flip_btn_ = new QToolButton(clip_row_);
  clip_flip_btn_->setText("Flip");
  clip_flip_btn_->setToolTip("Flip clipping plane normal direction");
  clip_flip_btn_->setFixedHeight(22);
  clip_lay->addWidget(clip_lbl);
  clip_lay->addWidget(clip_slider_, 1);
  clip_lay->addWidget(clip_coord_lbl_);
  clip_lay->addWidget(clip_flip_btn_);
  clip_row_->setVisible(false);
  root->addWidget(clip_row_);

  connect(render_seg_, &SegmentedControl::current_index_changed, this,
          &ViewportHud::render_mode_changed);
  connect(color_combo_, &QComboBox::currentIndexChanged, this,
          &ViewportHud::color_by_changed);
  connect(clip_combo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
    clip_row_->setVisible(idx != 0);
    adjustSize();
    emit clip_changed(idx, clip_slider_->value() / 1000.0f);
  });
  connect(clip_slider_, &QSlider::valueChanged, this, [this](int val) {
    emit clip_changed(clip_combo_->currentIndex(), val / 1000.0f);
  });
  connect(clip_flip_btn_, &QToolButton::clicked, this, &ViewportHud::clip_flipped);
  connect(grid_btn_, &QToolButton::toggled, this, &ViewportHud::grid_toggled);
  connect(ortho_btn_, &QToolButton::toggled, this, &ViewportHud::ortho_toggled);

  set_dark_theme(false);
  adjustSize();
}

void ViewportHud::set_dark_theme(bool dark) {
  const Tokens& t = tokens_for(dark ? ThemeMode::Dark : ThemeMode::Light);
  setStyleSheet(QString("QFrame#ViewportHud { background-color: %1;"
                        " border: 1px solid %2; border-radius: 6px; }")
                    .arg(t.bg_surface, t.border_strong));
}

void ViewportHud::set_render_index(int idx) { render_seg_->set_current_index(idx); }

void ViewportHud::set_color_by_index(int idx) {
  color_combo_->blockSignals(true);
  color_combo_->setCurrentIndex(idx);
  color_combo_->blockSignals(false);
}

void ViewportHud::set_clip_state(int axis_idx, int slider_val, double world_coord_cm) {
  clip_combo_->blockSignals(true);
  clip_slider_->blockSignals(true);
  clip_combo_->setCurrentIndex(axis_idx);
  clip_slider_->setValue(slider_val);
  clip_row_->setVisible(axis_idx != 0);
  clip_coord_lbl_->setText(QString("%1 cm").arg(world_coord_cm, 0, 'f', 2));
  clip_combo_->blockSignals(false);
  clip_slider_->blockSignals(false);
  adjustSize();
}

void ViewportHud::set_grid_checked(bool on) {
  grid_btn_->blockSignals(true);
  grid_btn_->setChecked(on);
  grid_btn_->blockSignals(false);
}

void ViewportHud::set_ortho_checked(bool on) {
  ortho_btn_->blockSignals(true);
  ortho_btn_->setChecked(on);
  ortho_btn_->blockSignals(false);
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
  add_btn(IconId::Measure, "Measure Distance (M)", 2);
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

  connect(pick_grp_, &QButtonGroup::idClicked, this,
          &ViewportLeftToolbar::pick_mode_requested);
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
  if (auto* b = pick_grp_->button(mode)) {
    pick_grp_->blockSignals(true);
    b->setChecked(true);
    pick_grp_->blockSignals(false);
  }
}

WelcomeOverlay::WelcomeOverlay(QWidget* parent) : QFrame(parent) {
  setObjectName("ViewportHud");
  setMinimumWidth(340);
  auto* lay = new QVBoxLayout(this);
  lay->setContentsMargins(20, 16, 20, 16);
  lay->setSpacing(10);

  auto* title = new QLabel("cad2dagmc — 3D Workspace", this);
  title->setStyleSheet("font-size: 9.5pt; font-weight: normal;");
  title->setAlignment(Qt::AlignCenter);

  auto* sub = new QLabel(
      "Drop a STEP, IGES, BREP, H5M, VTK, or STL file here — or click Import", this);
  sub->setProperty("role", "muted");
  sub->setAlignment(Qt::AlignCenter);
  sub->setWordWrap(true);

  auto* btn_row = new QHBoxLayout();
  btn_row->setSpacing(8);
  auto* btn_imp = new QPushButton("Import CAD / Mesh...", this);
  btn_imp->setProperty("primary", true);
  btn_imp->setMinimumWidth(145);
  auto* btn_open = new QPushButton("Open Project...", this);
  btn_open->setMinimumWidth(130);
  connect(btn_imp, &QPushButton::clicked, this, &WelcomeOverlay::import_clicked);
  connect(btn_open, &QPushButton::clicked, this, &WelcomeOverlay::open_project_clicked);
  btn_row->addStretch();
  btn_row->addWidget(btn_imp);
  btn_row->addWidget(btn_open);
  btn_row->addStretch();

  auto* rec_box = new QWidget(this);
  recent_lay_ = new QVBoxLayout(rec_box);
  recent_lay_->setContentsMargins(0, 4, 0, 0);
  recent_lay_->setSpacing(3);

  lay->addWidget(title);
  lay->addWidget(sub);
  lay->addLayout(btn_row);
  lay->addWidget(rec_box);

  set_dark_theme(false);
  refresh_recent_files();
}

void WelcomeOverlay::set_dark_theme(bool dark) {
  const Tokens& t = tokens_for(dark ? ThemeMode::Dark : ThemeMode::Light);
  setStyleSheet(QString("QFrame#ViewportHud { background-color: %1;"
                        " border: 1px solid %2; border-radius: 6px; }")
                    .arg(t.bg_surface, t.border_strong));
}

void WelcomeOverlay::refresh_recent_files() {
  if (!recent_lay_) return;
  while (QLayoutItem* item = recent_lay_->takeAt(0)) {
    if (QWidget* w = item->widget()) w->deleteLater();
    delete item;
  }
  QSettings settings("cad2dagmc", "cad2dagmc-gui");
  const QStringList list = settings.value("recentFiles").toStringList();
  for (int i = 0; i < std::min<int>(3, list.size()); ++i) {
    const QString path = list[i];
    auto* b = new QToolButton(this);
    b->setText("Recent: " + QFileInfo(path).fileName());
    b->setToolTip(path);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(b, &QToolButton::clicked, this,
            [this, path] { emit recent_file_clicked(path); });
    recent_lay_->addWidget(b);
  }
  adjustSize();
}

}  // namespace cad2dagmc::gui
