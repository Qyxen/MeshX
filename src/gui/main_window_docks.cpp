// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

#include <QDockWidget>
#include <QFormLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QVBoxLayout>

#include "cad2dagmc/gui/command_exec.hpp"

namespace cad2dagmc::gui {

void MainWindow::setup_docks() {
  // Left Dock: Tabbed Explorer (Model Tree | Materials & BCs)
  auto* tree_dock = new QDockWidget("Explorer", this);
  tree_dock->setObjectName("ModelTreeDock");
  auto* explorer_tabs = new QTabWidget(tree_dock);
  auto* tree_panel = new QWidget(explorer_tabs);
  auto* tree_lay = new QVBoxLayout(tree_panel);
  tree_filter_ = new QLineEdit(tree_panel);
  tree_filter_->setPlaceholderText("Filter volumes...");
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
  volume_tree_->setHeaderLabels({"ID", "Name", "Material", "Volume"});
  volume_tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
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
  explorer_tabs->addTab(materials_panel_, "Materials & BCs");
  tree_dock->setWidget(explorer_tabs);
  addDockWidget(Qt::LeftDockWidgetArea, tree_dock);

  // Right Dock: Pipeline Stepper + Context Properties Inspector
  auto* pipe_dock = new QDockWidget("Pipeline & Inspector", this);
  pipe_dock->setObjectName("PipelineDock");
  auto* scroll = new QScrollArea(pipe_dock);
  scroll->setWidgetResizable(true);
  auto* panel = new QWidget(scroll);
  auto* lay = new QVBoxLayout(panel);

  auto* heal_box = new QGroupBox("1. Heal", panel);
  auto* heal_form = new QFormLayout(heal_box);
  heal_tol_ = new QDoubleSpinBox(heal_box);
  heal_tol_->setDecimals(8);
  heal_tol_->setRange(1e-9, 1.0);
  heal_tol_->setValue(1e-6);
  auto* btn_heal = new QPushButton("Run Heal", heal_box);
  connect(btn_heal, &QPushButton::clicked, this, &MainWindow::on_heal);
  heal_form->addRow("Tolerance:", heal_tol_);
  heal_form->addRow(btn_heal);
  lay->addWidget(heal_box);

  auto* imp_box = new QGroupBox("2. Imprint & Merge", panel);
  auto* imp_form = new QFormLayout(imp_box);
  imprint_fuzzy_ = new QDoubleSpinBox(imp_box);
  imprint_fuzzy_->setDecimals(8);
  imprint_fuzzy_->setRange(0.0, 1.0);
  imprint_fuzzy_->setValue(0.0);
  overlap_policy_ = new QComboBox(imp_box);
  overlap_policy_->addItems({"error", "priority", "split", "ignore"});
  auto* btn_imp = new QPushButton("Run Imprint", imp_box);
  connect(btn_imp, &QPushButton::clicked, this, &MainWindow::on_imprint);
  imp_form->addRow("Fuzzy (0=auto):", imprint_fuzzy_);
  imp_form->addRow("Overlaps:", overlap_policy_);
  imp_form->addRow(btn_imp);
  lay->addWidget(imp_box);

  auto* mat_box = new QGroupBox("3. Materials & Graveyard", panel);
  auto* mat_form = new QFormLayout(mat_box);
  mat_glob_ = new QLineEdit("*", mat_box);
  mat_name_ = new QLineEdit("steel", mat_box);
  auto* btn_mat = new QPushButton("Assign by Glob", mat_box);
  connect(btn_mat, &QPushButton::clicked, this, &MainWindow::on_assign_material);
  graveyard_cb_ = new QCheckBox("Add Graveyard shell (preview)", mat_box);
  connect(graveyard_cb_, &QCheckBox::toggled, this, [this](bool on) {
    viewport_->set_graveyard_preview(on);
  });
  mat_form->addRow("Glob:", mat_glob_);
  mat_form->addRow("Material:", mat_name_);
  mat_form->addRow(btn_mat);
  mat_form->addRow(graveyard_cb_);
  lay->addWidget(mat_box);

  auto* fac_box = new QGroupBox("4. Faceting", panel);
  auto* fac_form = new QFormLayout(fac_box);
  auto* fac_preset = new QComboBox(fac_box);
  fac_preset->addItems({"Medium (Balanced)", "Coarse (Fast)", "Fine (High Accuracy)", "Custom"});
  deflection_ = new QDoubleSpinBox(fac_box);
  deflection_->setDecimals(6);
  deflection_->setRange(0.0, 10.0);
  deflection_->setValue(0.01);
  angular_deg_ = new QDoubleSpinBox(fac_box);
  angular_deg_->setRange(1.0, 60.0);
  angular_deg_->setValue(15.0);
  connect(fac_preset, &QComboBox::currentIndexChanged, this, [this](int idx) {
    if (idx == 0) { deflection_->setValue(0.01); angular_deg_->setValue(15.0); }
    else if (idx == 1) { deflection_->setValue(0.05); angular_deg_->setValue(25.0); }
    else if (idx == 2) { deflection_->setValue(0.002); angular_deg_->setValue(8.0); }
  });
  auto* btn_fac = new QPushButton("Run Facet", fac_box);
  connect(btn_fac, &QPushButton::clicked, this, &MainWindow::on_facet);
  fac_form->addRow("Preset:", fac_preset);
  fac_form->addRow("Deflection (0=auto):", deflection_);
  fac_form->addRow("Angular (deg):", angular_deg_);
  fac_form->addRow(btn_fac);
  lay->addWidget(fac_box);

  auto* ver_box = new QGroupBox("5. Verify & Export", panel);
  auto* ver_form = new QFormLayout(ver_box);
  ray_samples_ = new QSpinBox(ver_box);
  ray_samples_->setRange(0, 100000);
  ray_samples_->setValue(1000);
  auto* btn_ver = new QPushButton("Run Verify", ver_box);
  connect(btn_ver, &QPushButton::clicked, this, &MainWindow::on_verify);
  auto* btn_exp = new QPushButton("Export .h5m...", ver_box);
  btn_exp->setProperty("primary", true);
  connect(btn_exp, &QPushButton::clicked, this, &MainWindow::on_export_h5m);
  auto* btn_rec = new QPushButton("Save Recipe (.yaml)...", ver_box);
  connect(btn_rec, &QPushButton::clicked, this, &MainWindow::on_save_recipe);
  auto* btn_py = new QPushButton("Export Python (.py)...", ver_box);
  connect(btn_py, &QPushButton::clicked, this, &MainWindow::on_export_python);
  ver_form->addRow("Ray samples:", ray_samples_);
  ver_form->addRow(btn_ver);
  ver_form->addRow(btn_exp);
  ver_form->addRow(btn_rec);
  ver_form->addRow(btn_py);
  lay->addWidget(ver_box);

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

  auto* right_split = new QSplitter(Qt::Vertical, pipe_dock);
  right_split->addWidget(scroll);
  right_split->addWidget(props_panel_);
  right_split->setStretchFactor(0, 3);
  right_split->setStretchFactor(1, 1);
  pipe_dock->setWidget(right_split);
  addDockWidget(Qt::RightDockWidgetArea, pipe_dock);

  // Bottom Dock: AGroX-style Command Line
  auto* cmd_dock = new QDockWidget("Command Line", this);
  cmd_dock->setObjectName("CommandLineDock");
  command_dock_ = new CommandDockWidget(cmd_dock);
  connect(command_dock_, &CommandDockWidget::command_requested, this,
          [this](const QString& cmd) { execute_command(cmd, true); });
  connect(command_dock_, &CommandDockWidget::script_requested, this,
          &MainWindow::enqueue_commands);
  cmd_dock->setWidget(command_dock_);
  addDockWidget(Qt::BottomDockWidgetArea, cmd_dock);
}

}  // namespace cad2dagmc::gui
