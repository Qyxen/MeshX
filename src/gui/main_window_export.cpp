// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QSettings>
#include <QStatusBar>
#include <QTextStream>

#include "cad2dagmc/gui/command_exec.hpp"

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
  bool refacet_before_export = false;
  if (project_.has_geometry()) {
    QDialog dlg(this);
    dlg.setWindowTitle("Export DAGMC .h5m — Mesh Size Settings");
    auto* form = new QFormLayout(&dlg);

    auto* min_sb = new QDoubleSpinBox(&dlg);
    min_sb->setDecimals(5);
    min_sb->setRange(0.0, 1e5);
    min_sb->setValue(settings_.min_size);

    auto* max_sb = new QDoubleSpinBox(&dlg);
    max_sb->setDecimals(5);
    max_sb->setRange(0.0, 1e5);
    max_sb->setValue(settings_.max_size);

    auto* defl_sb = new QDoubleSpinBox(&dlg);
    defl_sb->setDecimals(6);
    defl_sb->setRange(0.0, 10.0);
    defl_sb->setValue(settings_.deflection);

    auto* ang_sb = new QDoubleSpinBox(&dlg);
    ang_sb->setRange(1.0, 60.0);
    ang_sb->setValue(settings_.angular_deg);

    const std::size_t n_local =
        project_.volume_mesh_sizes().size() + project_.surface_mesh_sizes().size();
    auto* local_lbl = new QLabel(
        QString("%1 local volume/surface override(s) active").arg(n_local), &dlg);

    auto* refacet_cb = new QCheckBox("Re-facet with these mesh sizes before export", &dlg);
    refacet_cb->setChecked(true);

    form->addRow("Min mesh size (0=auto):", min_sb);
    form->addRow("Max mesh size (0=auto):", max_sb);
    form->addRow("Deflection (0=auto):", defl_sb);
    form->addRow("Angular (deg):", ang_sb);
    form->addRow("Local overrides:", local_lbl);
    form->addRow(refacet_cb);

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
    refacet_before_export = refacet_cb->isChecked();
  }

  const QString path = QFileDialog::getSaveFileName(
      this, "Export DAGMC .h5m", "model.h5m", "DAGMC H5M (*.h5m)");
  if (path.isEmpty()) return;

  if (refacet_before_export) {
    QStringList cmds;
    if (settings_.graveyard) {
      cmds.append(QString("graveyard %1 %2")
                      .arg(settings_.gy_margin)
                      .arg(settings_.gy_thickness));
    }
    cmds.append(QString("facet %1 %2 %3 %4")
                    .arg(settings_.deflection, 0, 'g', 6)
                    .arg(settings_.angular_deg, 0, 'g', 4)
                    .arg(settings_.min_size, 0, 'g', 6)
                    .arg(settings_.max_size, 0, 'g', 6));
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
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
    command_dock_->log_error("Cannot write recipe file: " + path);
    return;
  }
  QTextStream out(&f);
  out << "units: cm\n";
  out << "input: " << (last_import_path_.isEmpty() ? "model.step" : last_import_path_) << "\n";
  out << "heal:\n  enabled: true\n  tolerance: " << settings_.heal_tol << "\n";
  out << "imprint:\n  enabled: true\n  fuzzy: " << settings_.imprint_fuzzy << "\n";
  out << "  overlaps: " << QString::fromStdString(settings_.overlaps) << "\n";
  out << "graveyard:\n  enabled: " << (settings_.graveyard ? "true" : "false")
      << "\n  margin: " << settings_.gy_margin
      << "\n  thickness: " << settings_.gy_thickness << "\n";
  out << "facet:\n  deflection: " << settings_.deflection
      << "\n  angular_deg: " << settings_.angular_deg << "\n";
  out << "verify:\n  ray_samples: " << settings_.ray_samples << "\n";
  out << "output:\n  h5m: model.h5m\n";
  command_dock_->log_info("Saved recipe: " + path);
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

}  // namespace cad2dagmc::gui
