// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QTextStream>

#include "cad2dagmc/gui/command_exec.hpp"

namespace cad2dagmc::gui {

void MainWindow::on_export_h5m() {
  bool refacet_before_export = false;
  if (project_.has_geometry()) {
    QDialog dlg(this);
    dlg.setWindowTitle("Export DAGMC .h5m — Mesh Size Settings");
    auto* form = new QFormLayout(&dlg);

    auto* min_sb = new QDoubleSpinBox(&dlg);
    min_sb->setDecimals(5);
    min_sb->setRange(0.0, 1e5);
    min_sb->setValue(min_mesh_size_->value());

    auto* max_sb = new QDoubleSpinBox(&dlg);
    max_sb->setDecimals(5);
    max_sb->setRange(0.0, 1e5);
    max_sb->setValue(max_mesh_size_->value());

    auto* defl_sb = new QDoubleSpinBox(&dlg);
    defl_sb->setDecimals(6);
    defl_sb->setRange(0.0, 10.0);
    defl_sb->setValue(deflection_->value());

    auto* ang_sb = new QDoubleSpinBox(&dlg);
    ang_sb->setRange(1.0, 60.0);
    ang_sb->setValue(angular_deg_->value());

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
    min_mesh_size_->setValue(min_sb->value());
    max_mesh_size_->setValue(max_sb->value());
    deflection_->setValue(defl_sb->value());
    angular_deg_->setValue(ang_sb->value());
    refacet_before_export = refacet_cb->isChecked();
  }

  const QString path = QFileDialog::getSaveFileName(
      this, "Export DAGMC .h5m", "model.h5m", "DAGMC H5M (*.h5m)");
  if (path.isEmpty()) return;

  if (refacet_before_export) {
    QStringList cmds;
    if (graveyard_cb_->isChecked()) {
      cmds.append(QString("graveyard %1 %2")
                      .arg(graveyard_margin_)
                      .arg(graveyard_thickness_));
    }
    cmds.append(QString("facet %1 %2 %3 %4")
                    .arg(deflection_->value(), 0, 'g', 6)
                    .arg(angular_deg_->value(), 0, 'g', 4)
                    .arg(min_mesh_size_->value(), 0, 'g', 6)
                    .arg(max_mesh_size_->value(), 0, 'g', 6));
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
  out << "heal:\n  enabled: true\n  tolerance: " << heal_tol_->value() << "\n";
  out << "imprint:\n  enabled: true\n  fuzzy: " << imprint_fuzzy_->value() << "\n";
  out << "  overlaps: " << overlap_policy_->currentText() << "\n";
  out << "graveyard:\n  enabled: " << (graveyard_cb_->isChecked() ? "true" : "false")
      << "\n  margin: 0.20\n  thickness: 5.0\n";
  out << "facet:\n  deflection: " << deflection_->value()
      << "\n  angular_deg: " << angular_deg_->value() << "\n";
  out << "verify:\n  ray_samples: " << ray_samples_->value() << "\n";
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
  out << "proj.heal(tolerance=" << heal_tol_->value() << ")\n";
  out << "proj.imprint(fuzzy=" << imprint_fuzzy_->value()
      << ", overlaps=\"" << overlap_policy_->currentText() << "\")\n";
  for (const auto& v : project_.volumes()) {
    if (!v.material.empty()) {
      out << "proj.assign_material([" << v.id << "], \""
          << QString::fromStdString(v.material) << "\")\n";
    }
  }
  if (graveyard_cb_->isChecked()) {
    out << "proj.enable_graveyard(margin_fraction=0.20, thickness=5.0)\n";
  }
  out << "proj.facet(deflection=" << deflection_->value()
      << ", angular_deg=" << angular_deg_->value() << ")\n";
  out << "report = proj.verify(ray_samples=" << ray_samples_->value() << ")\n";
  out << "print(report.text_report)\n";
  out << "proj.export_dagmc(\"model.h5m\")\n";
  command_dock_->log_info("Exported Python script: " + path);
}

}  // namespace cad2dagmc::gui
