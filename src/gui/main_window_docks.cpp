// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

#include <QButtonGroup>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QTextStream>
#include <QVBoxLayout>

#include "cad2dagmc/gui/collapsible_card.hpp"
#include "cad2dagmc/gui/command_exec.hpp"

namespace cad2dagmc::gui {

void MainWindow::setup_docks() {
  // Left Dock: Tabbed Explorer (Volumes | Materials & BCs)
  tree_dock_ = new QDockWidget("EXPLORER", this);
  tree_dock_->setObjectName("ModelTreeDock");
  tree_dock_->setMinimumWidth(260);
  tree_dock_->setTitleBarWidget(new DockTitleBar("EXPLORER", tree_dock_));
  auto* explorer_tabs = new QTabWidget(tree_dock_);
  auto* tree_panel = new QWidget(explorer_tabs);
  auto* tree_lay = new QVBoxLayout(tree_panel);
  tree_lay->setContentsMargins(6, 6, 6, 6);
  tree_lay->setSpacing(6);

  tree_filter_ = new QLineEdit(tree_panel);
  tree_filter_->setPlaceholderText("Search volumes or materials...");
  connect(tree_filter_, &QLineEdit::textChanged, this, [this](const QString&) {
    apply_tree_filter();
  });

  // Quick filter pills: All | Unassigned | Hidden
  auto* pill_row = new QHBoxLayout();
  pill_row->setContentsMargins(0, 0, 0, 0);
  pill_row->setSpacing(4);
  auto* filter_grp = new QButtonGroup(tree_panel);
  filter_grp->setExclusive(true);
  const char* pill_names[3] = {"All", "Unassigned", "Hidden"};
  for (int i = 0; i < 3; ++i) {
    auto* b = new QToolButton(tree_panel);
    b->setText(pill_names[i]);
    b->setCheckable(true);
    b->setChecked(i == 0);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    filter_grp->addButton(b, i);
    pill_row->addWidget(b);
  }
  connect(filter_grp, &QButtonGroup::idClicked, this, [this](int idx) {
    tree_filter_mode_ = idx;
    apply_tree_filter();
  });

  volume_tree_ = new QTreeWidget(tree_panel);
  volume_tree_->setHeaderLabels({"ID", "Name", "Material / BC", "Size"});
  volume_tree_->setRootIsDecorated(true);
  volume_tree_->setAlternatingRowColors(true);
  volume_tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  auto* hdr = volume_tree_->header();
  hdr->setStretchLastSection(false);
  hdr->setSectionResizeMode(0, QHeaderView::Fixed);
  hdr->setSectionResizeMode(1, QHeaderView::Stretch);
  hdr->setSectionResizeMode(2, QHeaderView::Interactive);
  hdr->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  volume_tree_->setColumnWidth(0, 56);
  volume_tree_->setColumnWidth(2, 82);

  connect(volume_tree_, &QTreeWidget::itemSelectionChanged, this, [this] {
    const auto items = volume_tree_->selectedItems();
    if (items.size() == 1 && items.first()->data(0, Qt::UserRole).toInt() == 1) {
      app_state_.select_surface(items.first()->data(0, Qt::UserRole + 1).toUInt());
      return;
    }
    std::set<std::uint32_t> sel;
    for (auto* item : items) {
      if (item->data(0, Qt::UserRole).toInt() == 0) {
        sel.insert(item->data(0, Qt::UserRole + 1).toUInt());
      }
    }
    app_state_.select_volumes(sel);
  });
  connect(volume_tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int col) {
    if (col != 0 || item->data(0, Qt::UserRole).toInt() != 0) return;
    auto hidden = app_state_.selection().hidden;
    const std::uint32_t id = item->data(0, Qt::UserRole + 1).toUInt();
    if (item->checkState(0) == Qt::Checked) hidden.erase(id);
    else hidden.insert(id);
    app_state_.set_hidden(hidden);
  });
  connect(volume_tree_, &QTreeWidget::itemDoubleClicked, this,
          [this](QTreeWidgetItem* item, int) {
            if (item->data(0, Qt::UserRole).toInt() != 0) return;
            bool ok = false;
            const QString mat = QInputDialog::getText(
                this, "Assign Material",
                "Material name for " + item->text(1) + ":", QLineEdit::Normal,
                item->text(2), &ok);
            if (ok && !mat.isEmpty()) {
              execute_command("material id " + item->text(0) + " " +
                                  quote_command_arg(mat),
                              false);
            }
          });
  tree_lay->addWidget(tree_filter_);
  tree_lay->addLayout(pill_row);
  tree_lay->addWidget(volume_tree_);
  explorer_tabs->addTab(tree_panel, "Volumes");

  materials_panel_ = new MaterialsPanel(explorer_tabs);
  connect(materials_panel_, &MaterialsPanel::material_selected_volumes_requested, this,
          [this](const QString& mat) {
            if (worker_) return;
            const auto& sel = app_state_.selection().volumes;
            if (sel.empty()) {
              command_dock_->log_error("Select one or more volumes first.");
              return;
            }
            std::vector<std::uint32_t> ids(sel.begin(), sel.end());
            project_.assign_material(ids, mat.toStdString(), true);
            mark_dirty();
            refresh_snapshot();
            refresh_volume_tree();
            refresh_viewport_colors();
            update_properties_panel(sel);
            command_dock_->echo_command("material selected " + quote_command_arg(mat));
          });
  connect(materials_panel_, &MaterialsPanel::material_glob_requested, this,
          [this](const QString& glob, const QString& mat) {
            execute_command("material " + quote_command_arg(glob) + " " +
                                quote_command_arg(mat),
                            false);
          });
  connect(materials_panel_, &MaterialsPanel::auto_assign_cad_names_requested, this,
          [this] {
            if (worker_) return;
            const std::size_t n = project_.assign_from_cad_names();
            mark_dirty();
            refresh_snapshot();
            refresh_volume_tree();
            refresh_viewport_colors();
            command_dock_->log_info(
                QString("Auto-assigned materials from CAD names to %1 volume(s).").arg(n));
          });
  connect(materials_panel_, &MaterialsPanel::select_volumes_requested, &app_state_,
          &AppState::select_volumes);
  connect(materials_panel_, &MaterialsPanel::assign_plane_bc_requested, this,
          [this](int axis, double offset, const QString& kind, double tol) {
            if (worker_) return;
            const Vec3 pt = (axis == 0) ? Vec3{offset, 0, 0}
                                        : ((axis == 1) ? Vec3{0, offset, 0} : Vec3{0, 0, offset});
            const Vec3 nm = (axis == 0) ? Vec3{1, 0, 0}
                                        : ((axis == 1) ? Vec3{0, 1, 0} : Vec3{0, 0, 1});
            const std::size_t n =
                project_.assign_bc_by_plane(pt, nm, kind.toStdString(), tol);
            mark_dirty();
            refresh_snapshot();
            refresh_viewport_colors();
            command_dock_->log_info(
                QString("Assigned '%1' BC to %2 surface(s).").arg(kind).arg(n));
            command_dock_->echo_command(
                QString("bc plane %1 %2 %3 %4 %5 %6 %7")
                    .arg(pt.x).arg(pt.y).arg(pt.z).arg(nm.x).arg(nm.y).arg(nm.z).arg(kind));
          });
  explorer_tabs->addTab(materials_panel_, "Materials && BCs");
  tree_dock_->setWidget(explorer_tabs);
  addDockWidget(Qt::LeftDockWidgetArea, tree_dock_);

  // Right Dock: Collapsible Pipeline Stepper + Context Properties Inspector
  pipe_dock_ = new QDockWidget("PIPELINE & INSPECTOR", this);
  pipe_dock_->setObjectName("PipelineDock");
  pipe_dock_->setMinimumWidth(300);
  pipe_dock_->setTitleBarWidget(new DockTitleBar("PIPELINE & INSPECTOR", pipe_dock_));
  auto* scroll = new QScrollArea(pipe_dock_);
  scroll->setWidgetResizable(true);
  auto* panel = new QWidget(scroll);
  auto* lay = new QVBoxLayout(panel);
  lay->setContentsMargins(6, 6, 6, 6);
  lay->setSpacing(6);

  // 1. Heal (first incomplete step expanded by default per GUI-0.8)
  auto* heal_card = new CollapsibleCard("1.", "Heal Geometry", true, panel);
  auto* heal_form = new QFormLayout();
  heal_tol_ = new QDoubleSpinBox(heal_card);
  heal_tol_->setDecimals(8);
  heal_tol_->setRange(1e-9, 1.0);
  heal_tol_->setValue(settings_.heal_tol);
  connect(heal_tol_, &QDoubleSpinBox::valueChanged, this, [this](double v) { settings_.heal_tol = v; mark_dirty(); });
  auto* btn_heal = new QPushButton("Run Heal", heal_card);
  connect(btn_heal, &QPushButton::clicked, this, &MainWindow::on_heal);
  heal_form->addRow("Tolerance:", heal_tol_);
  heal_card->body_layout()->addLayout(heal_form);
  heal_card->body_layout()->addWidget(btn_heal);
  lay->addWidget(heal_card);

  // 2. Imprint & Merge
  auto* imp_card = new CollapsibleCard("2.", "Imprint && Merge", false, panel);
  auto* imp_form = new QFormLayout();
  imprint_fuzzy_ = new QDoubleSpinBox(imp_card);
  imprint_fuzzy_->setDecimals(8);
  imprint_fuzzy_->setRange(0.0, 1.0);
  imprint_fuzzy_->setValue(settings_.imprint_fuzzy);
  connect(imprint_fuzzy_, &QDoubleSpinBox::valueChanged, this, [this](double v) { settings_.imprint_fuzzy = v; mark_dirty(); });
  overlap_policy_ = new QComboBox(imp_card);
  overlap_policy_->addItems({"error", "priority", "split", "ignore"});
  connect(overlap_policy_, &QComboBox::currentTextChanged, this, [this](const QString& t) { settings_.overlaps = t.toStdString(); mark_dirty(); });
  auto* btn_imp = new QPushButton("Run Imprint", imp_card);
  connect(btn_imp, &QPushButton::clicked, this, &MainWindow::on_imprint);
  imp_form->addRow("Fuzzy (0=auto):", imprint_fuzzy_);
  imp_form->addRow("Overlaps:", overlap_policy_);
  imp_card->body_layout()->addLayout(imp_form);
  imp_card->body_layout()->addWidget(btn_imp);
  lay->addWidget(imp_card);

  // 3. Graveyard Shell
  auto* mat_card = new CollapsibleCard("3.", "Graveyard Shell", false, panel);
  auto* mat_form = new QFormLayout();
  graveyard_cb_ = new QCheckBox("Enable Graveyard shell (3D preview)", mat_card);
  graveyard_margin_sb_ = new QDoubleSpinBox(mat_card);
  graveyard_margin_sb_->setDecimals(3);
  graveyard_margin_sb_->setRange(0.01, 5.0);
  graveyard_margin_sb_->setValue(settings_.gy_margin);
  graveyard_thick_sb_ = new QDoubleSpinBox(mat_card);
  graveyard_thick_sb_->setDecimals(3);
  graveyard_thick_sb_->setRange(0.01, 1e4);
  graveyard_thick_sb_->setValue(settings_.gy_thickness);
  auto update_gy_preview = [this] {
    settings_.graveyard = graveyard_cb_->isChecked();
    settings_.gy_margin = graveyard_margin_sb_->value();
    settings_.gy_thickness = graveyard_thick_sb_->value();
    viewport_->set_graveyard_preview(settings_.graveyard,
                                     settings_.gy_margin, settings_.gy_thickness);
    mark_dirty();
  };
  connect(graveyard_cb_, &QCheckBox::toggled, this, update_gy_preview);
  connect(graveyard_margin_sb_, &QDoubleSpinBox::valueChanged, this, update_gy_preview);
  connect(graveyard_thick_sb_, &QDoubleSpinBox::valueChanged, this, update_gy_preview);
  mat_form->addRow("Margin frac:", graveyard_margin_sb_);
  mat_form->addRow("Thickness:", graveyard_thick_sb_);
  mat_card->body_layout()->addWidget(graveyard_cb_);
  mat_card->body_layout()->addLayout(mat_form);
  lay->addWidget(mat_card);

  // 4. Faceting & Mesh Size
  auto* fac_card = new CollapsibleCard("4.", "Faceting && Mesh Size", false, panel);
  auto* fac_form = new QFormLayout();
  auto* fac_preset = new QComboBox(fac_card);
  fac_preset->addItems({"Medium (Balanced)", "Coarse (Fast)", "Fine (High Accuracy)", "Custom"});
  deflection_ = new QDoubleSpinBox(fac_card);
  deflection_->setDecimals(6);
  deflection_->setRange(0.0, 10.0);
  deflection_->setValue(settings_.deflection);
  connect(deflection_, &QDoubleSpinBox::valueChanged, this, [this](double v) { settings_.deflection = v; mark_dirty(); });
  angular_deg_ = new QDoubleSpinBox(fac_card);
  angular_deg_->setRange(1.0, 60.0);
  angular_deg_->setValue(settings_.angular_deg);
  connect(angular_deg_, &QDoubleSpinBox::valueChanged, this, [this](double v) { settings_.angular_deg = v; mark_dirty(); });
  min_mesh_size_ = new QDoubleSpinBox(fac_card);
  min_mesh_size_->setDecimals(5);
  min_mesh_size_->setRange(0.0, 1e5);
  min_mesh_size_->setValue(settings_.min_size);
  connect(min_mesh_size_, &QDoubleSpinBox::valueChanged, this, [this](double v) { settings_.min_size = v; mark_dirty(); });
  max_mesh_size_ = new QDoubleSpinBox(fac_card);
  max_mesh_size_->setDecimals(5);
  max_mesh_size_->setRange(0.0, 1e5);
  max_mesh_size_->setValue(settings_.max_size);
  connect(max_mesh_size_, &QDoubleSpinBox::valueChanged, this, [this](double v) { settings_.max_size = v; mark_dirty(); });
  connect(fac_preset, &QComboBox::currentIndexChanged, this, [this](int idx) {
    if (idx <= 2) {
      const auto p = facet_preset_values(idx);
      deflection_->setValue(p.deflection);
      angular_deg_->setValue(p.angular_deg);
    }
  });
  auto* btn_fac = new QPushButton("Run Facet", fac_card);
  connect(btn_fac, &QPushButton::clicked, this, &MainWindow::on_facet);
  fac_form->addRow("Preset:", fac_preset);
  fac_form->addRow("Deflection:", deflection_);
  fac_form->addRow("Angular (deg):", angular_deg_);
  fac_form->addRow("Min size:", min_mesh_size_);
  fac_form->addRow("Max size:", max_mesh_size_);
  fac_card->body_layout()->addLayout(fac_form);

  local_override_lbl_ = new QLabel("0 active override(s) — edit in Inspector", fac_card);
  local_override_lbl_->setProperty("role", "muted");
  auto* btn_clr_loc = new QPushButton("Clear Local Overrides", fac_card);
  connect(btn_clr_loc, &QPushButton::clicked, this,
          [this] { execute_command("meshsize clear", false); });
  fac_card->body_layout()->addWidget(local_override_lbl_);
  fac_card->body_layout()->addWidget(btn_clr_loc);
  fac_card->body_layout()->addWidget(btn_fac);
  lay->addWidget(fac_card);

  // 5. Verify & Export
  auto* ver_card = new CollapsibleCard("5.", "Verify && Export", false, panel);
  auto* ver_form = new QFormLayout();
  ray_samples_ = new QSpinBox(ver_card);
  ray_samples_->setRange(0, 100000);
  ray_samples_->setValue(static_cast<int>(settings_.ray_samples));
  connect(ray_samples_, &QSpinBox::valueChanged, this, [this](int v) {
    settings_.ray_samples = static_cast<std::size_t>(v);
    mark_dirty();
  });
  ver_form->addRow("Ray samples:", ray_samples_);
  ver_card->body_layout()->addLayout(ver_form);

  auto* btn_ver = new QPushButton("Run Verify", ver_card);
  connect(btn_ver, &QPushButton::clicked, this, &MainWindow::on_verify);
  auto* btn_exp = new QPushButton("Export .h5m...", ver_card);
  btn_exp->setProperty("primary", true);
  connect(btn_exp, &QPushButton::clicked, this, &MainWindow::on_export_h5m);
  auto* exp_row = new QHBoxLayout();
  auto* btn_rec = new QPushButton("Save Recipe", ver_card);
  connect(btn_rec, &QPushButton::clicked, this, &MainWindow::on_save_recipe);
  auto* btn_py = new QPushButton("Export Python", ver_card);
  connect(btn_py, &QPushButton::clicked, this, &MainWindow::on_export_python);
  exp_row->addWidget(btn_rec);
  exp_row->addWidget(btn_py);
  ver_card->body_layout()->addWidget(btn_ver);
  ver_card->body_layout()->addWidget(btn_exp);
  ver_card->body_layout()->addLayout(exp_row);
  lay->addWidget(ver_card);

  lay->addStretch();
  scroll->setWidget(panel);

  props_panel_ = new PropertiesPanel(pipe_dock_);
  connect(props_panel_, &PropertiesPanel::material_assign_requested, this,
          [this](const std::vector<std::uint32_t>& ids, const QString& mat) {
            if (worker_) return;
            project_.assign_material(ids, mat.toStdString(), true);
            mark_dirty();
            refresh_snapshot();
            refresh_volume_tree();
            refresh_viewport_colors();
            std::set<std::uint32_t> s(ids.begin(), ids.end());
            update_properties_panel(s);
            command_dock_->echo_command("material selected " + quote_command_arg(mat));
          });
  connect(props_panel_, &PropertiesPanel::local_mesh_size_requested, this,
          [this](const std::vector<std::uint32_t>& ids, double mn, double mx) {
            if (worker_) return;
            for (std::uint32_t vid : ids) {
              project_.set_volume_mesh_size(vid, mn, mx);
              command_dock_->echo_command(
                  QString("meshsize vol %1 %2 %3").arg(vid).arg(mn).arg(mx));
            }
            mark_dirty();
            refresh_snapshot();
            command_dock_->log_info(
                QString("Set local mesh size (min=%1, max=%2) on %3 volume(s).")
                    .arg(mn).arg(mx).arg(ids.size()));
          });
  connect(props_panel_, &PropertiesPanel::surface_mesh_size_requested, this,
          [this](std::uint32_t sid, double mn, double mx) {
            execute_command(
                QString("meshsize surf %1 %2 %3").arg(sid).arg(mn).arg(mx), false);
          });

  auto* right_split = new QSplitter(Qt::Vertical, pipe_dock_);
  right_split->addWidget(scroll);
  right_split->addWidget(props_panel_);
  right_split->setStretchFactor(0, 1);
  right_split->setStretchFactor(1, 1);
  pipe_dock_->setWidget(right_split);
  addDockWidget(Qt::RightDockWidgetArea, pipe_dock_);

  // Bottom Dock: Command Line, Diagnostics & Report
  cmd_dock_ = new QDockWidget("COMMAND LINE & DIAGNOSTICS", this);
  cmd_dock_->setObjectName("CommandLineDock");
  cmd_dock_->setTitleBarWidget(new DockTitleBar("COMMAND LINE & DIAGNOSTICS", cmd_dock_));
  command_dock_ = new CommandDockWidget(cmd_dock_);
  connect(command_dock_, &CommandDockWidget::command_requested, this,
          [this](const QString& cmd) { execute_command(cmd, true); });
  connect(command_dock_, &CommandDockWidget::script_requested, this,
          &MainWindow::enqueue_commands);
  connect(command_dock_, &CommandDockWidget::error_logged, this, [this] {
    if (cmd_dock_) cmd_dock_->show();
    if (toast_) toast_->show_message("Operation error — check Console / Diagnostics", true);
  });
  connect(command_dock_, &CommandDockWidget::diagnostic_activated, this,
          [this](std::uint32_t, Vec3 location) {
            viewport_->focus_point(location);
          });
  cmd_dock_->setWidget(command_dock_);
  addDockWidget(Qt::BottomDockWidgetArea, cmd_dock_);
}

void MainWindow::sync_widgets_from_settings() {
  if (heal_tol_) heal_tol_->setValue(settings_.heal_tol);
  if (imprint_fuzzy_) imprint_fuzzy_->setValue(settings_.imprint_fuzzy);
  if (overlap_policy_) overlap_policy_->setCurrentText(QString::fromStdString(settings_.overlaps));
  if (graveyard_cb_) graveyard_cb_->setChecked(settings_.graveyard);
  if (graveyard_margin_sb_) graveyard_margin_sb_->setValue(settings_.gy_margin);
  if (graveyard_thick_sb_) graveyard_thick_sb_->setValue(settings_.gy_thickness);
  if (deflection_) deflection_->setValue(settings_.deflection);
  if (angular_deg_) angular_deg_->setValue(settings_.angular_deg);
  if (min_mesh_size_) min_mesh_size_->setValue(settings_.min_size);
  if (max_mesh_size_) max_mesh_size_->setValue(settings_.max_size);
  if (ray_samples_) ray_samples_->setValue(static_cast<int>(settings_.ray_samples));
}

void MainWindow::refresh_volume_tree() {
  const auto& hidden = app_state_.selection().hidden;
  volume_tree_->blockSignals(true);
  volume_tree_->clear();
  for (const auto& v : snapshot_.volumes) {
    auto* item = new QTreeWidgetItem(volume_tree_);
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    item->setCheckState(0, hidden.count(v.id) ? Qt::Unchecked : Qt::Checked);
    item->setData(0, Qt::UserRole, 0);
    item->setData(0, Qt::UserRole + 1, v.id);
    item->setText(0, QString::number(v.id));
    item->setText(1, QString::fromStdString(v.name));
    item->setText(2, QString::fromStdString(v.material));
    item->setText(3, QString::number(v.volume, 'g', 5));

    for (const auto& s : snapshot_.surfaces) {
      if (s.fwd_vol != v.id && s.rev_vol != v.id) continue;
      auto* s_item = new QTreeWidgetItem(item);
      s_item->setData(0, Qt::UserRole, 1);
      s_item->setData(0, Qt::UserRole + 1, s.id);
      const bool shared = (s.fwd_vol != 0 && s.rev_vol != 0);
      s_item->setText(0, QString("S%1").arg(s.id));
      s_item->setText(1, shared ? QString("Surface #%1 (shared)").arg(s.id)
                                : QString("Surface #%1").arg(s.id));
      s_item->setText(2, QString::fromStdString(s.bc));
      s_item->setText(3, QString::number(s.area, 'g', 4));
    }
  }
  volume_tree_->blockSignals(false);
  apply_tree_filter();
  if (materials_panel_) materials_panel_->refresh(snapshot_.volumes);
}

void MainWindow::sync_selection_to_tree(const std::set<std::uint32_t>& selected) {
  volume_tree_->blockSignals(true);
  volume_tree_->clearSelection();
  for (int i = 0; i < volume_tree_->topLevelItemCount(); ++i) {
    auto* item = volume_tree_->topLevelItem(i);
    if (selected.count(item->text(0).toUInt()) != 0) item->setSelected(true);
  }
  volume_tree_->blockSignals(false);
}

void MainWindow::sync_visibility_to_tree(const std::set<std::uint32_t>& hidden) {
  volume_tree_->blockSignals(true);
  for (int i = 0; i < volume_tree_->topLevelItemCount(); ++i) {
    auto* item = volume_tree_->topLevelItem(i);
    item->setCheckState(0, hidden.count(item->text(0).toUInt()) == 0 ? Qt::Checked : Qt::Unchecked);
  }
  volume_tree_->blockSignals(false);
}

void MainWindow::update_properties_panel(const std::set<std::uint32_t>& selected) {
  if (!props_panel_) return;
  std::vector<api::VolumeSummary> vols;
  for (const auto& v : snapshot_.volumes) {
    if (selected.count(v.id) != 0) vols.push_back(v);
  }
  std::size_t adj = 0;
  for (const auto& s : snapshot_.surfaces) {
    if (selected.count(s.fwd_vol) != 0 || selected.count(s.rev_vol) != 0) ++adj;
  }
  props_panel_->set_selection(vols, adj, snapshot_.vol_mesh_sizes);
}

void MainWindow::update_surface_properties(std::uint32_t surface_id) {
  if (!props_panel_) return;
  if (surface_id == 0) { props_panel_->set_selection({}, 0); return; }
  for (const auto& s : snapshot_.surfaces) {
    if (s.id == surface_id) { props_panel_->set_surface_selection(s, snapshot_.surf_mesh_sizes); return; }
  }
}

void MainWindow::apply_tree_filter() {
  const QString q = tree_filter_ ? tree_filter_->text() : QString();
  const auto& hidden = app_state_.selection().hidden;
  for (int i = 0; i < volume_tree_->topLevelItemCount(); ++i) {
    auto* item = volume_tree_->topLevelItem(i);
    const std::uint32_t vid = item->data(0, Qt::UserRole + 1).toUInt();
    const bool text_ok = q.isEmpty() || item->text(1).contains(q, Qt::CaseInsensitive) ||
                         item->text(2).contains(q, Qt::CaseInsensitive);
    const bool mode_ok = (tree_filter_mode_ == 0) ||
                         (tree_filter_mode_ == 1 && item->text(2).trimmed().isEmpty()) ||
                         (tree_filter_mode_ == 2 && hidden.count(vid) != 0);
    item->setHidden(!(text_ok && mode_ok));
  }
}

}  // namespace cad2dagmc::gui
