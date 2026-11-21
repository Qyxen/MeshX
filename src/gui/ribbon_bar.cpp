// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/ribbon_bar.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

#include "cad2dagmc/gui/design_tokens.hpp"

namespace cad2dagmc::gui {

RibbonBar::RibbonBar(QWidget* parent) : QWidget(parent) {
  setObjectName("CommandRibbon");
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  tabs_ = new QTabWidget(this);
  tabs_->setObjectName("RibbonTabs");
  tabs_->setDocumentMode(true);
  tabs_->setFixedHeight(106);

  // Corner theme toggle on the tab strip
  btn_theme_ = new QToolButton(tabs_);
  btn_theme_->setText("Dark Mode");
  btn_theme_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  btn_theme_->setFixedHeight(26);
  icon_bindings_.push_back({btn_theme_, IconId::ThemeToggle, false});
  connect(btn_theme_, &QToolButton::clicked, this, &RibbonBar::theme_toggled);
  tabs_->setCornerWidget(btn_theme_, Qt::TopRightCorner);

  pick_group_ = new QButtonGroup(this);
  pick_group_->setExclusive(true);

  // --- Tab 1: Home ---
  {
    auto* page = new QWidget(tabs_);
    auto* lay = new QHBoxLayout(page);
    lay->setContentsMargins(8, 4, 8, 4);
    lay->setSpacing(8);

    btn_import_ = make_btn("Import", IconId::Import, page);
    btn_export_ = make_btn("Export .h5m", IconId::Export, page);
    auto* b_rec = make_btn("Recipe", IconId::Recipe, page);
    auto* b_py = make_btn("Python", IconId::Script, page);
    connect(btn_import_, &QToolButton::clicked, this, &RibbonBar::import_clicked);
    connect(btn_export_, &QToolButton::clicked, this, &RibbonBar::export_clicked);
    connect(b_rec, &QToolButton::clicked, this, &RibbonBar::save_recipe_clicked);
    connect(b_py, &QToolButton::clicked, this, &RibbonBar::export_python_clicked);
    lay->addWidget(make_group("File", {btn_import_, btn_export_, b_rec, b_py}, page));

    btn_run_ = make_btn("Run All", IconId::RunAll, page, false, true);
    auto* b_heal = make_btn("Heal", IconId::Heal, page);
    auto* b_imp = make_btn("Imprint", IconId::Imprint, page);
    auto* b_fac = make_btn("Facet", IconId::Facet, page);
    btn_verify_ = make_btn("Verify", IconId::Verify, page);
    connect(btn_run_, &QToolButton::clicked, this, &RibbonBar::run_all_clicked);
    connect(b_heal, &QToolButton::clicked, this, &RibbonBar::heal_clicked);
    connect(b_imp, &QToolButton::clicked, this, &RibbonBar::imprint_clicked);
    connect(b_fac, &QToolButton::clicked, this, &RibbonBar::facet_clicked);
    connect(btn_verify_, &QToolButton::clicked, this, &RibbonBar::verify_clicked);
    lay->addWidget(make_group("Pipeline", {btn_run_, b_heal, b_imp, b_fac, btn_verify_}, page));

    btn_pick_vol_ = make_btn("Volume", IconId::PickVolume, page, true);
    btn_pick_surf_ = make_btn("Surface", IconId::PickSurface, page, true);
    btn_pick_meas_ = make_btn("Measure", IconId::Measure, page, true);
    btn_pick_vol_->setChecked(true);
    pick_group_->addButton(btn_pick_vol_, 0);
    pick_group_->addButton(btn_pick_surf_, 1);
    pick_group_->addButton(btn_pick_meas_, 2);
    connect(pick_group_, &QButtonGroup::idClicked, this, &RibbonBar::pick_mode_changed);
    lay->addWidget(make_group("Selection Mode", {btn_pick_vol_, btn_pick_surf_, btn_pick_meas_}, page));

    lay->addStretch();
    tabs_->addTab(page, "Home");
  }

  // --- Tab 2: Geometry & Mesh ---
  {
    auto* page = new QWidget(tabs_);
    auto* lay = new QHBoxLayout(page);
    lay->setContentsMargins(8, 4, 8, 4);
    lay->setSpacing(8);

    auto* b_heal = make_btn("Heal", IconId::Heal, page);
    auto* b_imp = make_btn("Imprint", IconId::Imprint, page);
    connect(b_heal, &QToolButton::clicked, this, &RibbonBar::heal_clicked);
    connect(b_imp, &QToolButton::clicked, this, &RibbonBar::imprint_clicked);
    lay->addWidget(make_group("Topology", {b_heal, b_imp}, page));

    auto* b_c = make_btn("Coarse", IconId::Facet, page);
    auto* b_m = make_btn("Medium", IconId::Facet, page);
    auto* b_f = make_btn("Fine", IconId::Facet, page);
    auto* b_go = make_btn("Run Facet", IconId::Play, page, false, true);
    auto* b_clr = make_btn("Clear Local", IconId::Trash, page);
    connect(b_c, &QToolButton::clicked, this, [this] { emit preset_clicked(1); });
    connect(b_m, &QToolButton::clicked, this, [this] { emit preset_clicked(0); });
    connect(b_f, &QToolButton::clicked, this, [this] { emit preset_clicked(2); });
    connect(b_go, &QToolButton::clicked, this, &RibbonBar::facet_clicked);
    connect(b_clr, &QToolButton::clicked, this, &RibbonBar::clear_mesh_overrides_clicked);
    lay->addWidget(make_group("Faceting & Local Sizing", {b_c, b_m, b_f, b_go, b_clr}, page));

    lay->addStretch();
    tabs_->addTab(page, "Geometry && Mesh");
  }

  // --- Tab 3: Materials & BCs ---
  {
    auto* page = new QWidget(tabs_);
    auto* lay = new QHBoxLayout(page);
    lay->setContentsMargins(8, 4, 8, 4);
    lay->setSpacing(8);

    auto* b_auto = make_btn("Auto CAD", IconId::Materials, page);
    auto* b_cmat = make_btn("By Material", IconId::Materials, page);
    auto* b_cbc = make_btn("By BC", IconId::Boundary, page);
    auto* b_gy = make_btn("Graveyard", IconId::Graveyard, page, true);
    connect(b_auto, &QToolButton::clicked, this, &RibbonBar::auto_assign_materials_clicked);
    connect(b_cmat, &QToolButton::clicked, this, [this] { emit color_by_clicked(1); });
    connect(b_cbc, &QToolButton::clicked, this, [this] { emit color_by_clicked(3); });
    connect(b_gy, &QToolButton::toggled, this, &RibbonBar::graveyard_toggled);
    lay->addWidget(make_group("DAGMC Attribution", {b_auto, b_cmat, b_cbc, b_gy}, page));

    lay->addStretch();
    tabs_->addTab(page, "Materials && BCs");
  }

  // --- Tab 4: View & Inspect ---
  {
    auto* page = new QWidget(tabs_);
    auto* lay = new QHBoxLayout(page);
    lay->setContentsMargins(8, 4, 8, 4);
    lay->setSpacing(8);

    auto* b_se = make_btn("Shaded", IconId::Shaded, page);
    auto* b_w = make_btn("Wireframe", IconId::Wireframe, page);
    auto* b_x = make_btn("X-Ray", IconId::XRay, page);
    connect(b_se, &QToolButton::clicked, this, [this] { emit render_mode_clicked(0); });
    connect(b_w, &QToolButton::clicked, this, [this] { emit render_mode_clicked(2); });
    connect(b_x, &QToolButton::clicked, this, [this] { emit render_mode_clicked(3); });
    lay->addWidget(make_group("Display", {b_se, b_w, b_x}, page));

    auto* b_fit = make_btn("Fit View", IconId::FitView, page);
    auto* b_iso = make_btn("Iso", IconId::ViewIso, page);
    auto* b_fr = make_btn("Front", IconId::ViewFront, page);
    auto* b_rt = make_btn("Right", IconId::ViewRight, page);
    auto* b_tp = make_btn("Top", IconId::ViewTop, page);
    connect(b_fit, &QToolButton::clicked, this, &RibbonBar::fit_clicked);
    connect(b_iso, &QToolButton::clicked, this, [this] { emit standard_view_clicked(45, 30); });
    connect(b_fr, &QToolButton::clicked, this, [this] { emit standard_view_clicked(0, 0); });
    connect(b_rt, &QToolButton::clicked, this, [this] { emit standard_view_clicked(90, 0); });
    connect(b_tp, &QToolButton::clicked, this, [this] { emit standard_view_clicked(0, 89); });
    lay->addWidget(make_group("Camera", {b_fit, b_iso, b_fr, b_rt, b_tp}, page));

    auto* b_clrm = make_btn("Clear Ruler", IconId::Eraser, page);
    connect(b_clrm, &QToolButton::clicked, this, &RibbonBar::clear_measure_clicked);
    lay->addWidget(make_group("Measurement", {b_clrm}, page));

    lay->addStretch();
    tabs_->addTab(page, "View && Inspect");
  }

  root->addWidget(tabs_);
}

QToolButton* RibbonBar::make_btn(const QString& label,
                                 IconId icon_id,
                                 QWidget* parent,
                                 bool checkable,
                                 bool primary) {
  auto* b = new QToolButton(parent);
  b->setText(label);
  b->setToolTip(label);
  b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
  b->setIconSize(QSize(20, 20));
  b->setMinimumSize(58, 48);
  b->setCheckable(checkable);
  if (primary) b->setProperty("primary", true);
  icon_bindings_.push_back({b, icon_id, primary});
  return b;
}

QWidget* RibbonBar::make_group(const QString& title,
                               const std::vector<QToolButton*>& buttons,
                               QWidget* parent) {
  auto* box = new QFrame(parent);
  box->setObjectName("RibbonGroup");
  auto* lay = new QVBoxLayout(box);
  lay->setContentsMargins(6, 2, 6, 2);
  lay->setSpacing(2);

  auto* row = new QHBoxLayout();
  row->setContentsMargins(0, 0, 0, 0);
  row->setSpacing(4);
  for (auto* b : buttons) row->addWidget(b);
  lay->addLayout(row);

  auto* lbl = new QLabel(title, box);
  lbl->setAlignment(Qt::AlignCenter);
  lbl->setProperty("role", "group");
  lay->addWidget(lbl);
  return box;
}

void RibbonBar::refresh_icons(const QColor& icon_color, bool dark_theme) {
  btn_theme_->setText(dark_theme ? "Light Mode" : "Dark Mode");
  const QColor on_accent(active_tokens().text_on_accent);
  for (const auto& b : icon_bindings_) {
    b.btn->setIcon(make_icon(b.id, b.always_white ? on_accent : icon_color, 20));
  }
}

void RibbonBar::set_busy(bool busy) {
  btn_import_->setEnabled(!busy);
  btn_run_->setEnabled(!busy);
  btn_verify_->setEnabled(!busy);
  btn_export_->setEnabled(!busy);
}

void RibbonBar::set_pick_mode(int mode) {
  if (auto* b = pick_group_->button(mode)) b->setChecked(true);
}

}  // namespace cad2dagmc::gui
