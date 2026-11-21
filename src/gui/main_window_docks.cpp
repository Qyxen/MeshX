// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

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
  auto* tree_dock = new QDockWidget("EXPLORER", this);
  tree_dock->setObjectName("ModelTreeDock");
  tree_dock->setMinimumWidth(275);
  auto* explorer_tabs = new QTabWidget(tree_dock);
  auto* tree_panel = new QWidget(explorer_tabs);
  auto* tree_lay = new QVBoxLayout(tree_panel);
  tree_lay->setContentsMargins(6, 6, 6, 6);
  tree_lay->setSpacing(6);

  tree_filter_ = new QLineEdit(tree_panel);
  tree_filter_->setPlaceholderText("Search volumes or materials...");
  connect(tree_filter_, &QLineEdit::textChanged, this, [this](const QString& q) {
    for (int i = 0; i < volume_tree_->topLevelItemCount(); ++i) {
      auto* item = volume_tree_->topLevelItem(i);
      const bool match = q.isEmpty() ||
                         item->text(1).contains(q, Qt::CaseInsensitive) ||
                         item->text(2).contains(q, Qt::CaseInsensitive);
      item->setHidden(!match);
    }
  });

  volume_tree_ = new QTreeWidget(tree_panel);
  volume_tree_->setHeaderLabels({"ID", "Name", "Material", "Vol"});
  volume_tree_->setRootIsDecorated(false);
  volume_tree_->setAlternatingRowColors(true);
  volume_tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  auto* hdr = volume_tree_->header();
  hdr->setStretchLastSection(false);
  hdr->setSectionResizeMode(0, QHeaderView::Fixed);
  hdr->setSectionResizeMode(1, QHeaderView::Stretch);
  hdr->setSectionResizeMode(2, QHeaderView::Interactive);
  hdr->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  volume_tree_->setColumnWidth(0, 48);
  volume_tree_->setColumnWidth(2, 76);

  connect(volume_tree_, &QTreeWidget::itemSelectionChanged, this, [this] {
    std::set<std::uint32_t> sel;
    for (auto* item : volume_tree_->selectedItems()) sel.insert(item->text(0).toUInt());
    viewport_->set_selected_volumes(sel);
    update_properties_panel(sel);
  });
  connect(volume_tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int col) {
    if (col != 0) return;
    auto hidden = viewport_->hidden_volumes();
    const std::uint32_t id = item->text(0).toUInt();
    if (item->checkState(0) == Qt::Checked) hidden.erase(id);
    else hidden.insert(id);
    viewport_->set_hidden_volumes(hidden);
  });
  connect(volume_tree_, &QTreeWidget::itemDoubleClicked, this,
          [this](QTreeWidgetItem* item, int) {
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
  tree_lay->addWidget(volume_tree_);
  explorer_tabs->addTab(tree_panel, "Volumes");

  materials_panel_ = new MaterialsPanel(explorer_tabs);
  connect(materials_panel_, &MaterialsPanel::material_selected_volumes_requested, this,
          [this](const QString& mat) {
            const auto& sel = viewport_->selected_volumes();
            if (sel.empty()) {
              command_dock_->log_error("Select one or more volumes first.");
              return;
            }
            std::vector<std::uint32_t> ids(sel.begin(), sel.end());
            project_.assign_material(ids, mat.toStdString(), true);
            refresh_volume_tree();
            refresh_viewport();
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
            const std::size_t n = project_.assign_from_cad_names();
            refresh_volume_tree();
            refresh_viewport();
            command_dock_->log_info(
                QString("Auto-assigned materials from CAD names to %1 volume(s).").arg(n));
          });
  connect(materials_panel_, &MaterialsPanel::select_volumes_requested, this,
          [this](const std::set<std::uint32_t>& ids) {
            viewport_->set_selected_volumes(ids);
            sync_selection_to_tree(ids);
            update_properties_panel(ids);
          });
  connect(materials_panel_, &MaterialsPanel::assign_plane_bc_requested, this,
          [this](int axis, double offset, const QString& kind, double tol) {
            const Vec3 pt = (axis == 0) ? Vec3{offset, 0, 0}
                                        : ((axis == 1) ? Vec3{0, offset, 0} : Vec3{0, 0, offset});
            const Vec3 nm = (axis == 0) ? Vec3{1, 0, 0}
                                        : ((axis == 1) ? Vec3{0, 1, 0} : Vec3{0, 0, 1});
            const std::size_t n =
                project_.assign_bc_by_plane(pt, nm, kind.toStdString(), tol);
            refresh_viewport();
            command_dock_->log_info(
                QString("Assigned '%1' BC to %2 surface(s).").arg(kind).arg(n));
            command_dock_->echo_command(
                QString("bc plane %1 %2 %3 %4 %5 %6 %7")
                    .arg(pt.x).arg(pt.y).arg(pt.z).arg(nm.x).arg(nm.y).arg(nm.z).arg(kind));
          });
  explorer_tabs->addTab(materials_panel_, "Materials && BCs");
  tree_dock->setWidget(explorer_tabs);
  addDockWidget(Qt::LeftDockWidgetArea, tree_dock);

  // Right Dock: Collapsible Pipeline Stepper + Context Properties Inspector
  auto* pipe_dock = new QDockWidget("PIPELINE & INSPECTOR", this);
  pipe_dock->setObjectName("PipelineDock");
  pipe_dock->setMinimumWidth(315);
  auto* scroll = new QScrollArea(pipe_dock);
  scroll->setWidgetResizable(true);
  auto* panel = new QWidget(scroll);
  auto* lay = new QVBoxLayout(panel);
  lay->setContentsMargins(6, 6, 6, 6);
  lay->setSpacing(6);

  // 1. Heal (collapsed by default so all 5 steps are visible at a glance)
  auto* heal_card = new CollapsibleCard("1.", "Heal Geometry", false, panel);
  auto* heal_form = new QFormLayout();
  heal_tol_ = new QDoubleSpinBox(heal_card);
  heal_tol_->setDecimals(8);
  heal_tol_->setRange(1e-9, 1.0);
  heal_tol_->setValue(1e-6);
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
  imprint_fuzzy_->setValue(0.0);
  overlap_policy_ = new QComboBox(imp_card);
  overlap_policy_->addItems({"error", "priority", "split", "ignore"});
  auto* btn_imp = new QPushButton("Run Imprint", imp_card);
  connect(btn_imp, &QPushButton::clicked, this, &MainWindow::on_imprint);
  imp_form->addRow("Fuzzy (0=auto):", imprint_fuzzy_);
  imp_form->addRow("Overlaps:", overlap_policy_);
  imp_card->body_layout()->addLayout(imp_form);
  imp_card->body_layout()->addWidget(btn_imp);
  lay->addWidget(imp_card);

  // 3. Materials & Graveyard
  auto* mat_card = new CollapsibleCard("3.", "Materials && Graveyard", false, panel);
  auto* mat_form = new QFormLayout();
  mat_glob_ = new QLineEdit("*", mat_card);
  mat_name_ = new QLineEdit("steel", mat_card);
  auto* btn_mat = new QPushButton("Assign by Glob", mat_card);
  connect(btn_mat, &QPushButton::clicked, this, &MainWindow::on_assign_material);
  graveyard_cb_ = new QCheckBox("Add Graveyard shell (3D preview)", mat_card);
  connect(graveyard_cb_, &QCheckBox::toggled, this, [this](bool on) {
    viewport_->set_graveyard_preview(on);
  });
  mat_form->addRow("Glob:", mat_glob_);
  mat_form->addRow("Material:", mat_name_);
  mat_card->body_layout()->addLayout(mat_form);
  mat_card->body_layout()->addWidget(btn_mat);
  mat_card->body_layout()->addWidget(graveyard_cb_);
  lay->addWidget(mat_card);

  // 4. Faceting & Local Mesh Size
  auto* fac_card = new CollapsibleCard("4.", "Faceting && Mesh Size", false, panel);
  auto* fac_form = new QFormLayout();
  auto* fac_preset = new QComboBox(fac_card);
  fac_preset->addItems({"Medium (Balanced)", "Coarse (Fast)", "Fine (High Accuracy)", "Custom"});
  deflection_ = new QDoubleSpinBox(fac_card);
  deflection_->setDecimals(6);
  deflection_->setRange(0.0, 10.0);
  deflection_->setValue(0.01);
  angular_deg_ = new QDoubleSpinBox(fac_card);
  angular_deg_->setRange(1.0, 60.0);
  angular_deg_->setValue(15.0);
  min_mesh_size_ = new QDoubleSpinBox(fac_card);
  min_mesh_size_->setDecimals(5);
  min_mesh_size_->setRange(0.0, 1e5);
  min_mesh_size_->setValue(0.0);
  max_mesh_size_ = new QDoubleSpinBox(fac_card);
  max_mesh_size_->setDecimals(5);
  max_mesh_size_->setRange(0.0, 1e5);
  max_mesh_size_->setValue(0.0);
  connect(fac_preset, &QComboBox::currentIndexChanged, this, [this](int idx) {
    if (idx == 0) { deflection_->setValue(0.01); angular_deg_->setValue(15.0); }
    else if (idx == 1) { deflection_->setValue(0.05); angular_deg_->setValue(25.0); }
    else if (idx == 2) { deflection_->setValue(0.002); angular_deg_->setValue(8.0); }
  });
  auto* btn_fac = new QPushButton("Run Facet", fac_card);
  connect(btn_fac, &QPushButton::clicked, this, &MainWindow::on_facet);
  fac_form->addRow("Preset:", fac_preset);
  fac_form->addRow("Deflection:", deflection_);
  fac_form->addRow("Angular (deg):", angular_deg_);
  fac_form->addRow("Min size:", min_mesh_size_);
  fac_form->addRow("Max size:", max_mesh_size_);
  fac_card->body_layout()->addLayout(fac_form);

  local_mesh_panel_ = new LocalMeshPanel(fac_card);
  connect(local_mesh_panel_, &LocalMeshPanel::override_set_requested, this,
          [this](bool is_surface, std::uint32_t id, double mn, double mx) {
            const QString kind = is_surface ? "surf" : "vol";
            execute_command(
                QString("meshsize %1 %2 %3 %4").arg(kind).arg(id).arg(mn).arg(mx), false);
          });
  connect(local_mesh_panel_, &LocalMeshPanel::override_clear_requested, this,
          [this] { execute_command("meshsize clear", false); });
  fac_card->body_layout()->addWidget(local_mesh_panel_);
  fac_card->body_layout()->addWidget(btn_fac);
  lay->addWidget(fac_card);

  // 5. Verify & Export
  auto* ver_card = new CollapsibleCard("5.", "Verify && Export", false, panel);
  auto* ver_form = new QFormLayout();
  ray_samples_ = new QSpinBox(ver_card);
  ray_samples_->setRange(0, 100000);
  ray_samples_->setValue(1000);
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

  props_panel_ = new PropertiesPanel(pipe_dock);
  connect(props_panel_, &PropertiesPanel::material_assign_requested, this,
          [this](const std::vector<std::uint32_t>& ids, const QString& mat) {
            project_.assign_material(ids, mat.toStdString(), true);
            refresh_volume_tree();
            refresh_viewport();
            std::set<std::uint32_t> s(ids.begin(), ids.end());
            sync_selection_to_tree(s);
            update_properties_panel(s);
            command_dock_->echo_command("material selected " + quote_command_arg(mat));
          });
  connect(props_panel_, &PropertiesPanel::local_mesh_size_requested, this,
          [this](const std::vector<std::uint32_t>& ids, double mn, double mx) {
            for (std::uint32_t vid : ids) {
              project_.set_volume_mesh_size(vid, mn, mx);
              command_dock_->echo_command(
                  QString("meshsize vol %1 %2 %3").arg(vid).arg(mn).arg(mx));
            }
            if (local_mesh_panel_) {
              local_mesh_panel_->refresh(project_.volume_mesh_sizes(),
                                         project_.surface_mesh_sizes());
            }
            command_dock_->log_info(
                QString("Set local mesh size (min=%1, max=%2) on %3 volume(s).")
                    .arg(mn).arg(mx).arg(ids.size()));
          });

  auto* right_split = new QSplitter(Qt::Vertical, pipe_dock);
  right_split->addWidget(scroll);
  right_split->addWidget(props_panel_);
  right_split->setStretchFactor(0, 3);
  right_split->setStretchFactor(1, 1);
  pipe_dock->setWidget(right_split);
  addDockWidget(Qt::RightDockWidgetArea, pipe_dock);

  // Bottom Dock: Command Line, Diagnostics & Report
  auto* cmd_dock = new QDockWidget("COMMAND LINE & DIAGNOSTICS", this);
  cmd_dock->setObjectName("CommandLineDock");
  command_dock_ = new CommandDockWidget(cmd_dock);
  connect(command_dock_, &CommandDockWidget::command_requested, this,
          [this](const QString& cmd) { execute_command(cmd, true); });
  connect(command_dock_, &CommandDockWidget::script_requested, this,
          &MainWindow::enqueue_commands);
  connect(command_dock_, &CommandDockWidget::diagnostic_activated, this,
          [this](std::uint32_t entity_id, Vec3 location) {
            viewport_->focus_point(location);
            if (entity_id != 0) {
              std::set<std::uint32_t> sel{entity_id};
              viewport_->set_selected_volumes(sel);
              sync_selection_to_tree(sel);
              update_properties_panel(sel);
            }
          });
  cmd_dock->setWidget(command_dock_);
  addDockWidget(Qt::BottomDockWidgetArea, cmd_dock);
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
    const bool vis = (hidden.count(item->text(0).toUInt()) == 0);
    item->setCheckState(0, vis ? Qt::Checked : Qt::Unchecked);
  }
  volume_tree_->blockSignals(false);
}

void MainWindow::update_properties_panel(const std::set<std::uint32_t>& selected) {
  if (!props_panel_) return;
  std::vector<api::VolumeSummary> vols;
  for (const auto& v : project_.volumes()) {
    if (selected.count(v.id) != 0) vols.push_back(v);
  }
  std::size_t adj_surfs = 0;
  for (const auto& s : project_.surfaces()) {
    if (selected.count(s.fwd_vol) != 0 || selected.count(s.rev_vol) != 0) ++adj_surfs;
  }
  props_panel_->set_selection(vols, adj_surfs, project_.volume_mesh_sizes());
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
