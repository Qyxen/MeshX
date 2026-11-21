// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QSet>
#include <QSettings>
#include <QStatusBar>
#include <QTextStream>
#include <QToolButton>

#include "cad2dagmc/gui/command_exec.hpp"
#include "cad2dagmc/gui/icons.hpp"

namespace cad2dagmc::gui {

void MainWindow::open_project_dir(const QString& dir_path) {
  if (dir_path.isEmpty() || worker_) return;
  const Status st = project_.load(dir_path.toStdString());
  if (st.is_err()) {
    command_dock_->log_error("Failed to open project: " +
                             QString::fromStdString(st.error().message));
    return;
  }
  current_project_dir_ = dir_path;
  QSettings sidecar(dir_path + "/gui_state.ini", QSettings::IniFormat);
  settings_.heal_tol = sidecar.value("heal_tol", settings_.heal_tol).toDouble();
  settings_.imprint_fuzzy = sidecar.value("imprint_fuzzy", settings_.imprint_fuzzy).toDouble();
  settings_.overlaps =
      sidecar.value("overlaps", QString::fromStdString(settings_.overlaps)).toString().toStdString();
  settings_.deflection = sidecar.value("deflection", settings_.deflection).toDouble();
  settings_.angular_deg = sidecar.value("angular_deg", settings_.angular_deg).toDouble();
  settings_.min_size = sidecar.value("min_size", settings_.min_size).toDouble();
  settings_.max_size = sidecar.value("max_size", settings_.max_size).toDouble();
  settings_.ray_samples =
      static_cast<std::size_t>(sidecar.value("ray_samples", QVariant::fromValue(settings_.ray_samples)).toULongLong());
  settings_.graveyard = sidecar.value("graveyard", settings_.graveyard).toBool();
  settings_.gy_margin = sidecar.value("gy_margin", settings_.gy_margin).toDouble();
  settings_.gy_thickness = sidecar.value("gy_thickness", settings_.gy_thickness).toDouble();

  std::set<std::uint32_t> hidden;
  for (const QString& s : sidecar.value("hidden_volumes").toStringList()) {
    hidden.insert(s.toUInt());
  }

  sync_widgets_from_settings();
  refresh_snapshot();
  refresh_volume_tree();
  app_state_.set_hidden(hidden);
  mark_dirty(false);
  command_dock_->log_info("Opened project: " + dir_path);
  statusBar()->showMessage("Opened project " + dir_path, 4000);
  if (snapshot_.has_geometry && !snapshot_.has_facets) {
    pending_commands_.prepend("facet");
    run_next_queued_command();
  } else {
    refresh_viewport(/*fit_camera=*/true);
  }
}

void MainWindow::save_project_dir(const QString& dir_path) {
  if (dir_path.isEmpty() || worker_) return;
  const Status st = project_.save(dir_path.toStdString());
  if (st.is_err()) {
    command_dock_->log_error("Failed to save project: " +
                             QString::fromStdString(st.error().message));
    return;
  }
  current_project_dir_ = dir_path;
  QSettings sidecar(dir_path + "/gui_state.ini", QSettings::IniFormat);
  sidecar.setValue("heal_tol", settings_.heal_tol);
  sidecar.setValue("imprint_fuzzy", settings_.imprint_fuzzy);
  sidecar.setValue("overlaps", QString::fromStdString(settings_.overlaps));
  sidecar.setValue("deflection", settings_.deflection);
  sidecar.setValue("angular_deg", settings_.angular_deg);
  sidecar.setValue("min_size", settings_.min_size);
  sidecar.setValue("max_size", settings_.max_size);
  sidecar.setValue("ray_samples", QVariant::fromValue<qulonglong>(settings_.ray_samples));
  sidecar.setValue("graveyard", settings_.graveyard);
  sidecar.setValue("gy_margin", settings_.gy_margin);
  sidecar.setValue("gy_thickness", settings_.gy_thickness);

  QStringList hidden_list;
  for (std::uint32_t vid : app_state_.selection().hidden) {
    hidden_list.append(QString::number(vid));
  }
  sidecar.setValue("hidden_volumes", hidden_list);
  sidecar.sync();
  mark_dirty(false);
  command_dock_->log_info("Saved project: " + dir_path);
  statusBar()->showMessage("Saved project " + dir_path, 4000);
}

void MainWindow::on_open_project() {
  const QString dir = QFileDialog::getExistingDirectory(this, "Open cad2dagmc Project Folder");
  if (!dir.isEmpty()) open_project_dir(dir);
}

void MainWindow::on_save_project() {
  if (current_project_dir_.isEmpty()) on_save_project_as();
  else save_project_dir(current_project_dir_);
}

void MainWindow::on_save_project_as() {
  const QString dir = QFileDialog::getExistingDirectory(this, "Save cad2dagmc Project Folder");
  if (!dir.isEmpty()) save_project_dir(dir);
}

void MainWindow::on_export_h5m() {
  QDialog dlg(this);
  dlg.setWindowTitle("Export DAGMC .h5m — Preflight & Mesh Settings");
  auto* form = new QFormLayout(&dlg);

  std::size_t un_cnt = 0;
  for (const auto& v : snapshot_.volumes) if (v.material.empty()) ++un_cnt;
  const bool verify_ok = (pipeline_state_[StepId::Verify].status == StepStatus::Done);
  const bool facet_ok = (pipeline_state_[StepId::Facet].status == StepStatus::Done);

  form->addRow("Preflight — Verify:",
               new Badge(verify_ok ? "Watertight Verified" : "Stale / Unverified",
                         verify_ok ? "pass" : "warn", &dlg));
  form->addRow("Preflight — Materials:",
               new Badge(un_cnt == 0 ? "All Volumes Assigned"
                                     : QString("%1 Unassigned Volume(s)").arg(un_cnt),
                         un_cnt == 0 ? "pass" : "warn", &dlg));
  form->addRow("Preflight — Graveyard:",
               new Badge(settings_.graveyard ? "Enabled" : "Disabled (Optional)",
                         settings_.graveyard ? "pass" : "info", &dlg));
  form->addRow("Preflight — Facets:",
               new Badge(facet_ok ? "Final Facets Ready" : "Preview / Stale Facets",
                         facet_ok ? "pass" : "warn", &dlg));

  auto* min_sb = new QDoubleSpinBox(&dlg);
  min_sb->setDecimals(5); min_sb->setRange(0.0, 1e5); min_sb->setValue(settings_.min_size);
  auto* max_sb = new QDoubleSpinBox(&dlg);
  max_sb->setDecimals(5); max_sb->setRange(0.0, 1e5); max_sb->setValue(settings_.max_size);
  auto* defl_sb = new QDoubleSpinBox(&dlg);
  defl_sb->setDecimals(6); defl_sb->setRange(0.0, 10.0); defl_sb->setValue(settings_.deflection);
  auto* ang_sb = new QDoubleSpinBox(&dlg);
  ang_sb->setRange(1.0, 60.0); ang_sb->setValue(settings_.angular_deg);

  auto* refacet_cb = new QCheckBox("Re-facet with these mesh sizes before export", &dlg);
  refacet_cb->setChecked(project_.has_geometry());
  refacet_cb->setEnabled(project_.has_geometry());
  auto* vtk_cb = new QCheckBox("Also export companion .vtk mesh", &dlg);

  form->addRow("Min mesh size (0=auto):", min_sb);
  form->addRow("Max mesh size (0=auto):", max_sb);
  form->addRow("Deflection (0=auto):", defl_sb);
  form->addRow("Angular (deg):", ang_sb);
  form->addRow(refacet_cb);
  form->addRow(vtk_cb);

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
  connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
  form->addRow(buttons);

  if (dlg.exec() != QDialog::Accepted) return;
  settings_.min_size = min_sb->value();
  settings_.max_size = max_sb->value();
  settings_.deflection = defl_sb->value();
  settings_.angular_deg = ang_sb->value();
  sync_widgets_from_settings();

  const QString path = QFileDialog::getSaveFileName(
      this, "Export DAGMC .h5m", "model.h5m", "DAGMC H5M (*.h5m)");
  if (path.isEmpty()) return;

  if (refacet_cb->isChecked() && project_.has_geometry()) {
    QStringList cmds;
    if (settings_.graveyard) {
      cmds.append(QString("graveyard %1 %2").arg(settings_.gy_margin).arg(settings_.gy_thickness));
    }
    cmds.append(QString("facet %1 %2 %3 %4")
                    .arg(settings_.deflection, 0, 'g', 6).arg(settings_.angular_deg, 0, 'g', 4)
                    .arg(settings_.min_size, 0, 'g', 6).arg(settings_.max_size, 0, 'g', 6));
    cmds.append("export " + quote_command_arg(path));
    enqueue_commands(cmds);
  } else {
    execute_command("export " + quote_command_arg(path), false);
  }
}

void MainWindow::on_save_recipe() {
  const QString path = QFileDialog::getSaveFileName(
      this, "Save Pipeline Recipe", "recipe.yaml", "YAML Recipe (*.yaml *.yml)");
  if (path.isEmpty()) return;
  api::Recipe r;
  r.units = "cm";
  r.input_file = last_import_path_.isEmpty() ? "model.step" : last_import_path_.toStdString();
  r.do_heal = true;
  r.heal_tol = settings_.heal_tol;
  r.do_imprint = true;
  r.imprint_fuzzy = settings_.imprint_fuzzy;
  r.overlaps = settings_.overlaps;
  for (const auto& v : snapshot_.volumes) {
    if (!v.material.empty()) r.material_globs.emplace_back(v.name.empty() ? "*" : v.name, v.material);
  }
  r.add_graveyard = settings_.graveyard;
  r.graveyard_margin = settings_.gy_margin;
  r.graveyard_thickness = settings_.gy_thickness;
  r.deflection = settings_.deflection;
  r.angular_deg = settings_.angular_deg;
  r.ray_samples = settings_.ray_samples;
  r.output_h5m = "model.h5m";
  const Status st = api::save_recipe_file(r, path.toStdString());
  if (st.is_err()) {
    command_dock_->log_error("Cannot write recipe file: " + QString::fromStdString(st.error().message));
    return;
  }
  command_dock_->log_info("Saved recipe: " + path);
}

void MainWindow::on_open_recipe() {
  const QString path = QFileDialog::getOpenFileName(
      this, "Open / Run Pipeline Recipe", "", "YAML Recipe (*.yaml *.yml);;All Files (*)");
  if (path.isEmpty()) return;
  auto res = api::load_recipe_file(path.toStdString());
  if (res.is_err()) {
    command_dock_->log_error("Cannot load recipe: " + QString::fromStdString(res.error().message));
    return;
  }
  const api::Recipe& r = res.value();
  settings_.heal_tol = r.heal_tol;
  settings_.imprint_fuzzy = r.imprint_fuzzy;
  settings_.overlaps = r.overlaps;
  settings_.graveyard = r.add_graveyard;
  settings_.gy_margin = r.graveyard_margin;
  settings_.gy_thickness = r.graveyard_thickness;
  settings_.deflection = r.deflection;
  settings_.angular_deg = r.angular_deg;
  settings_.ray_samples = r.ray_samples;
  sync_widgets_from_settings();
  command_dock_->log_info("Loaded recipe settings from: " + path);
  if (!r.input_file.empty() && QFile::exists(QString::fromStdString(r.input_file))) {
    open_cad_file(QString::fromStdString(r.input_file));
  }
}

void MainWindow::on_preferences() {
  QDialog dlg(this);
  dlg.setWindowTitle("cad2dagmc — Preferences");
  dlg.resize(440, 320);
  auto* lay = new QVBoxLayout(&dlg);
  auto* tabs = new QTabWidget(&dlg);

  auto* gen = new QWidget(tabs);
  auto* gf = new QFormLayout(gen);
  auto* theme_cb = new QComboBox(gen);
  theme_cb->addItems({"Light (Default Engineering)", "Dark"});
  theme_cb->setCurrentIndex(theme_ == ThemeMode::Dark ? 1 : 0);
  gf->addRow("Theme:", theme_cb);
  gf->addRow("Working Units:", new QLabel("cm (DAGMC standard)", gen));
  tabs->addTab(gen, "General");

  auto* vp = new QWidget(tabs);
  auto* vf = new QFormLayout(vp);
  auto* grid_cb = new QCheckBox("Show ground reference grid by default", vp);
  grid_cb->setChecked(true);
  auto* ortho_cb = new QCheckBox("Use orthographic projection", vp);
  vf->addRow(grid_cb);
  vf->addRow(ortho_cb);
  tabs->addTab(vp, "Viewport");

  auto* pipe = new QWidget(tabs);
  auto* pf = new QFormLayout(pipe);
  auto* defl_sb = new QDoubleSpinBox(pipe);
  defl_sb->setDecimals(6); defl_sb->setRange(0.0, 10.0); defl_sb->setValue(settings_.deflection);
  auto* rays_sb = new QSpinBox(pipe);
  rays_sb->setRange(0, 100000); rays_sb->setValue(static_cast<int>(settings_.ray_samples));
  pf->addRow("Default Deflection:", defl_sb);
  pf->addRow("Default Verify Rays:", rays_sb);
  tabs->addTab(pipe, "Pipeline Defaults");

  lay->addWidget(tabs, 1);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
  connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
  lay->addWidget(buttons);

  if (dlg.exec() == QDialog::Accepted) {
    apply_theme(theme_cb->currentIndex() == 1 ? ThemeMode::Dark : ThemeMode::Light);
    viewport_->set_show_grid(grid_cb->isChecked());
    viewport_->set_orthographic(ortho_cb->isChecked());
    settings_.deflection = defl_sb->value();
    settings_.ray_samples = static_cast<std::size_t>(rays_sb->value());
    sync_widgets_from_settings();
  }
}

void MainWindow::on_export_python() {
  const QString path = QFileDialog::getSaveFileName(
      this, "Export Python Script", "convert_dagmc.py", "Python Script (*.py)");
  if (path.isEmpty()) return;
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
    command_dock_->log_error("Cannot write Python script: " + path);
    return;
  }
  QTextStream out(&f);
  out << "#!/usr/bin/env python3\nimport cad2dagmc\n\n";
  out << "proj = cad2dagmc.Project(units=\"cm\")\n";
  out << "proj.import_cad(\""
      << (last_import_path_.isEmpty() ? "model.step" : last_import_path_) << "\")\n";
  out << "proj.heal(tolerance=" << settings_.heal_tol << ")\n";
  out << "proj.imprint(fuzzy=" << settings_.imprint_fuzzy
      << ", overlaps=\"" << QString::fromStdString(settings_.overlaps) << "\")\n";
  for (const auto& v : snapshot_.volumes) {
    if (!v.material.empty()) {
      out << "proj.assign_material([" << v.id << "], \""
          << QString::fromStdString(v.material) << "\")\n";
    }
  }
  if (settings_.graveyard) {
    out << "proj.enable_graveyard(margin_fraction=" << settings_.gy_margin
        << ", thickness=" << settings_.gy_thickness << ")\n";
  }
  out << "proj.facet(deflection=" << settings_.deflection
      << ", angular_deg=" << settings_.angular_deg << ")\n";
  out << "report = proj.verify(ray_samples=" << settings_.ray_samples << ")\n";
  out << "print(report.text_report)\n";
  out << "proj.export_dagmc(\"model.h5m\")\n";
  command_dock_->log_info("Exported Python script: " + path);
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
  if (!tree_model_ || !volume_tree_) return;
  if (category_tree_) {
    const QColor col = icon_color_for_theme(theme_);
    category_tree_->clear();
    auto* r_vols = new QTreeWidgetItem(category_tree_, {"Volumes", QString::number(snapshot_.volumes.size())});
    r_vols->setIcon(0, make_icon(IconId::PickVolume, col, 16));
    for (const auto& v : snapshot_.volumes) {
      auto* c = new QTreeWidgetItem(r_vols, {QString::fromStdString(v.name), QString::number(v.id)});
      c->setData(0, Qt::UserRole, 0);
      c->setData(0, Qt::UserRole + 1, v.id);
    }
    auto* r_surfs = new QTreeWidgetItem(category_tree_, {"Surfaces", QString::number(snapshot_.surfaces.size())});
    r_surfs->setIcon(0, make_icon(IconId::PickSurface, col, 16));
    for (const auto& s : snapshot_.surfaces) {
      auto* c = new QTreeWidgetItem(r_surfs, {QString("Surface %1").arg(s.id), QString::number(s.id)});
      c->setData(0, Qt::UserRole, 1);
      c->setData(0, Qt::UserRole + 1, s.id);
    }
    std::set<std::string> mats;
    std::size_t bcs = 0;
    for (const auto& v : snapshot_.volumes) if (!v.material.empty()) mats.insert(v.material);
    for (const auto& s : snapshot_.surfaces) if (!s.bc.empty()) ++bcs;
    auto* r_mats = new QTreeWidgetItem(category_tree_, {"Materials", QString::number(mats.size())});
    r_mats->setIcon(0, make_icon(IconId::Materials, col, 16));
    for (const auto& m : mats) new QTreeWidgetItem(r_mats, {QString::fromStdString(m), ""});
    auto* r_bcs = new QTreeWidgetItem(category_tree_, {"Boundary Conditions", QString::number(bcs)});
    r_bcs->setIcon(0, make_icon(IconId::Boundary, col, 16));
    auto* r_gy = new QTreeWidgetItem(category_tree_, {"Graveyard Shell", settings_.graveyard ? "Enabled" : "Off"});
    r_gy->setIcon(0, make_icon(IconId::Graveyard, col, 16));
  }
  QSet<std::uint32_t> expanded_vols;
  for (int i = 0; i < tree_proxy_->rowCount(); ++i) {
    const QModelIndex p_idx = tree_proxy_->index(i, 0);
    if (volume_tree_->isExpanded(p_idx)) {
      expanded_vols.insert(p_idx.data(EntityIdRole).toUInt());
    }
  }
  const std::map<std::string, QColor> custom_cols =
      materials_panel_ ? materials_panel_->material_colors() : std::map<std::string, QColor>{};
  tree_model_->set_snapshot(snapshot_, app_state_.selection().hidden, issue_entities_, custom_cols);
  for (std::uint32_t vid : expanded_vols) {
    const QModelIndex src = tree_model_->index_for_volume(vid);
    if (src.isValid()) volume_tree_->expand(tree_proxy_->mapFromSource(src));
  }
  sync_selection_to_tree(app_state_.selection().volumes);
  if (materials_panel_) materials_panel_->refresh(snapshot_.volumes);
  if (props_panel_) props_panel_->set_known_materials(tree_model_->known_materials());
}

void MainWindow::sync_selection_to_tree(const std::set<std::uint32_t>& selected) {
  if (!volume_tree_ || !volume_tree_->selectionModel()) return;
  auto* sm = volume_tree_->selectionModel();
  sm->blockSignals(true); sm->clearSelection();
  for (std::uint32_t vid : selected) {
    const QModelIndex p = tree_proxy_->mapFromSource(tree_model_->index_for_volume(vid));
    if (p.isValid()) sm->select(p, QItemSelectionModel::Select | QItemSelectionModel::Rows);
  }
  sm->blockSignals(false);
}

void MainWindow::sync_visibility_to_tree(const std::set<std::uint32_t>& hidden) {
  if (tree_model_) tree_model_->set_hidden_volumes(hidden);
}

void MainWindow::update_properties_panel(const std::set<std::uint32_t>& selected) {
  if (!props_panel_) return;
  std::vector<api::VolumeSummary> vols;
  for (const auto& v : snapshot_.volumes) if (selected.count(v.id) != 0) vols.push_back(v);
  std::size_t adj = 0;
  for (const auto& s : snapshot_.surfaces) if (selected.count(s.fwd_vol) != 0 || selected.count(s.rev_vol) != 0) ++adj;
  props_panel_->set_selection(vols, adj, snapshot_.vol_mesh_sizes);
}

void MainWindow::update_surface_properties(std::uint32_t surface_id) {
  if (!props_panel_) return;
  if (surface_id == 0) { props_panel_->set_selection({}, 0); return; }
  for (const auto& s : snapshot_.surfaces) {
    if (s.id == surface_id) { props_panel_->set_surface_selection(s, snapshot_.surf_mesh_sizes); return; }
  }
}

void MainWindow::apply_tree_filter() { if (tree_proxy_) tree_proxy_->invalidate(); }

void MainWindow::refresh_pipeline_cards() {
  if (!snapshot_.volumes.empty()) {
    std::size_t assigned = 0;
    for (const auto& v : snapshot_.volumes) if (!v.material.empty()) ++assigned;
    auto& ms = pipeline_state_[StepId::Materials];
    ms.summary = std::to_string(assigned) + " / " + std::to_string(snapshot_.volumes.size()) + " volumes assigned";
    if (ms.status != StepStatus::Stale) {
      ms.status = (assigned == snapshot_.volumes.size()) ? StepStatus::Done : StepStatus::Warning;
    }
  }
  if (cmd_mode_stack_ && cmd_mode_title_ && cmd_mode_badge_ && cmd_mode_summary_) {
    static const char* kTitles[6] = {"1. Import Geometry", "2. Heal B-Rep Geometry", "3. Imprint & Merge Surfaces",
                                     "4. Materials, BCs & Graveyard", "5. Faceting & Mesh Sizing", "6. Verify & Export DAGMC"};
    const int idx = std::clamp(cmd_mode_stack_->currentIndex(), 0, 5);
    cmd_mode_title_->setText(kTitles[idx]);
    const StepState& st = pipeline_state_.steps[static_cast<std::size_t>(idx)];
    cmd_mode_badge_->set_status(QString::fromLatin1(step_status_label(st.status, st.is_preview)),
                                step_status_role(st.status, st.is_preview));
    QString sum = st.summary.empty() ? "Configure parameters below" : QString::fromStdString(st.summary);
    if (st.seconds > 0.001) sum += QString("  (%1 s)").arg(st.seconds, 0, 'f', 2);
    cmd_mode_summary_->setText(sum);
  }
}

void MainWindow::rebuild_override_chips() {
  if (!override_chips_lay_ || !local_override_lbl_) return;
  while (QLayoutItem* item = override_chips_lay_->takeAt(0)) {
    if (QWidget* w = item->widget()) w->deleteLater();
    delete item;
  }
  const std::size_t n = snapshot_.vol_mesh_sizes.size() + snapshot_.surf_mesh_sizes.size();
  local_override_lbl_->setText(QString("%1 active override(s) — edit in Properties").arg(n));

  auto add_chip = [this](const QString& label, const QString& clear_cmd) {
    auto* row = new QWidget(override_chips_box_);
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(2, 1, 2, 1); h->setSpacing(4);
    auto* lbl = new QLabel(label, row); lbl->setProperty("role", "mono");
    auto* del_btn = new QToolButton(row); del_btn->setText("×");
    del_btn->setToolTip(tr("Remove this local mesh size override"));
    del_btn->setAccessibleName(tr("Remove this local mesh size override"));
    connect(del_btn, &QToolButton::clicked, this, [this, clear_cmd] { execute_command(clear_cmd, false); });
    h->addWidget(lbl, 1); h->addWidget(del_btn);
    override_chips_lay_->addWidget(row);
  };
  for (const auto& [vid, ov] : snapshot_.vol_mesh_sizes) {
    add_chip(QString("Vol #%1: min=%2 max=%3").arg(vid).arg(ov.min_size).arg(ov.max_size), QString("meshsize vol %1 0 0").arg(vid));
  }
  for (const auto& [sid, ov] : snapshot_.surf_mesh_sizes) {
    add_chip(QString("Surf #%1: min=%2 max=%3").arg(sid).arg(ov.min_size).arg(ov.max_size), QString("meshsize surf %1 0 0").arg(sid));
  }
}

void MainWindow::run_from_step(StepId start_step) {
  QStringList cmds;
  if (static_cast<int>(start_step) <= static_cast<int>(StepId::Heal) && snapshot_.has_geometry) cmds.append("heal");
  if (static_cast<int>(start_step) <= static_cast<int>(StepId::Imprint) && snapshot_.has_geometry) cmds.append("imprint");
  if (static_cast<int>(start_step) <= static_cast<int>(StepId::Facet) && snapshot_.has_geometry) cmds.append("facet");
  if (static_cast<int>(start_step) <= static_cast<int>(StepId::Verify)) cmds.append("verify");
  if (!cmds.isEmpty()) enqueue_commands(cmds);
}

}  // namespace cad2dagmc::gui
