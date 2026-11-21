// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

#include <QAction>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QScrollArea>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>

namespace cad2dagmc::gui {

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
  setWindowTitle("cad2dagmc — CAD to Watertight DAGMC");
  resize(1280, 800);
  setAcceptDrops(true);

  viewport_ = new ViewportWidget(this);
  setCentralWidget(viewport_);

  setup_menus_and_toolbar();
  setup_docks();
  statusBar()->showMessage("Ready — drop a STEP/IGES/BREP/STL file or click Import");
}

void MainWindow::setup_menus_and_toolbar() {
  QToolBar* tb = addToolBar("Main");
  tb->setMovable(false);

  auto* act_import = tb->addAction("Import CAD");
  connect(act_import, &QAction::triggered, this, &MainWindow::on_import);

  auto* act_run = tb->addAction("Run All");
  connect(act_run, &QAction::triggered, this, &MainWindow::on_run_all);

  auto* act_verify = tb->addAction("Verify");
  connect(act_verify, &QAction::triggered, this, &MainWindow::on_verify);

  auto* act_export = tb->addAction("Export .h5m");
  connect(act_export, &QAction::triggered, this, &MainWindow::on_export_h5m);

  tb->addSeparator();
  auto* act_fit = tb->addAction("Fit View");
  connect(act_fit, &QAction::triggered, viewport_, &ViewportWidget::fit_view);

  auto* act_wire = tb->addAction("Wireframe");
  act_wire->setCheckable(true);
  connect(act_wire, &QAction::toggled, viewport_, &ViewportWidget::set_wireframe);

  auto* act_xray = tb->addAction("X-Ray");
  act_xray->setCheckable(true);
  connect(act_xray, &QAction::toggled, viewport_, &ViewportWidget::set_xray);

  QMenu* file_menu = menuBar()->addMenu("&File");
  file_menu->addAction(act_import);
  file_menu->addAction(act_export);
  file_menu->addSeparator();
  file_menu->addAction("Quit", this, &QWidget::close);

  QMenu* view_menu = menuBar()->addMenu("&View");
  view_menu->addAction(act_fit);
  view_menu->addAction("Isometric", this, [this] { viewport_->set_standard_view(45, 30); });
  view_menu->addAction("Front (+X)", this, [this] { viewport_->set_standard_view(0, 0); });
  view_menu->addAction("Top (+Z)", this, [this] { viewport_->set_standard_view(0, 89); });
}

void MainWindow::setup_docks() {
  // Left Dock: Model Tree
  auto* tree_dock = new QDockWidget("Model Tree", this);
  auto* tree_panel = new QWidget(tree_dock);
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
  connect(volume_tree_, &QTreeWidget::itemDoubleClicked, this,
          [this](QTreeWidgetItem* item, int) {
            bool ok = false;
            const QString mat = QInputDialog::getText(
                this, "Assign Material",
                "Material name for " + item->text(1) + ":", QLineEdit::Normal,
                item->text(2), &ok);
            if (ok && !mat.isEmpty()) {
              project_.assign_material({item->text(0).toUInt()}, mat.toStdString());
              refresh_volume_tree();
            }
          });
  tree_lay->addWidget(tree_filter_);
  tree_lay->addWidget(volume_tree_);
  tree_dock->setWidget(tree_panel);
  addDockWidget(Qt::LeftDockWidgetArea, tree_dock);

  // Right Dock: Pipeline Wizard
  auto* pipe_dock = new QDockWidget("Pipeline", this);
  auto* scroll = new QScrollArea(pipe_dock);
  scroll->setWidgetResizable(true);
  auto* panel = new QWidget(scroll);
  auto* lay = new QVBoxLayout(panel);

  // Heal card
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

  // Imprint card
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

  // Materials & Graveyard card
  auto* mat_box = new QGroupBox("3. Materials & Graveyard", panel);
  auto* mat_form = new QFormLayout(mat_box);
  mat_glob_ = new QLineEdit("*", mat_box);
  mat_name_ = new QLineEdit("steel", mat_box);
  auto* btn_mat = new QPushButton("Assign by Glob", mat_box);
  connect(btn_mat, &QPushButton::clicked, this, &MainWindow::on_assign_material);
  graveyard_cb_ = new QCheckBox("Add Graveyard shell", mat_box);
  mat_form->addRow("Glob:", mat_glob_);
  mat_form->addRow("Material:", mat_name_);
  mat_form->addRow(btn_mat);
  mat_form->addRow(graveyard_cb_);
  lay->addWidget(mat_box);

  // Faceting card
  auto* fac_box = new QGroupBox("4. Faceting", panel);
  auto* fac_form = new QFormLayout(fac_box);
  deflection_ = new QDoubleSpinBox(fac_box);
  deflection_->setDecimals(6);
  deflection_->setRange(0.0, 10.0);
  deflection_->setValue(0.01);
  angular_deg_ = new QDoubleSpinBox(fac_box);
  angular_deg_->setRange(1.0, 60.0);
  angular_deg_->setValue(15.0);
  auto* btn_fac = new QPushButton("Run Facet", fac_box);
  connect(btn_fac, &QPushButton::clicked, this, &MainWindow::on_facet);
  fac_form->addRow("Deflection (0=auto):", deflection_);
  fac_form->addRow("Angular (deg):", angular_deg_);
  fac_form->addRow(btn_fac);
  lay->addWidget(fac_box);

  // Verify card
  auto* ver_box = new QGroupBox("5. Verify & Export", panel);
  auto* ver_form = new QFormLayout(ver_box);
  ray_samples_ = new QSpinBox(ver_box);
  ray_samples_->setRange(0, 100000);
  ray_samples_->setValue(1000);
  auto* btn_ver = new QPushButton("Run Verify", ver_box);
  connect(btn_ver, &QPushButton::clicked, this, &MainWindow::on_verify);
  auto* btn_exp = new QPushButton("Export .h5m...", ver_box);
  connect(btn_exp, &QPushButton::clicked, this, &MainWindow::on_export_h5m);
  ver_form->addRow("Ray samples:", ray_samples_);
  ver_form->addRow(btn_ver);
  ver_form->addRow(btn_exp);
  lay->addWidget(ver_box);

  lay->addStretch();
  scroll->setWidget(panel);
  pipe_dock->setWidget(scroll);
  addDockWidget(Qt::RightDockWidgetArea, pipe_dock);

  // Bottom Dock: Log & Verification Report
  auto* log_dock = new QDockWidget("Log & Verification Report", this);
  log_view_ = new QPlainTextEdit(log_dock);
  log_view_->setReadOnly(true);
  log_dock->setWidget(log_view_);
  addDockWidget(Qt::BottomDockWidgetArea, log_dock);
}

void MainWindow::log_message(const QString& text) {
  log_view_->appendPlainText(text);
  statusBar()->showMessage(text, 5000);
}

void MainWindow::refresh_volume_tree() {
  volume_tree_->clear();
  for (const auto& v : project_.volumes()) {
    auto* item = new QTreeWidgetItem(volume_tree_);
    item->setText(0, QString::number(v.id));
    item->setText(1, QString::fromStdString(v.name));
    item->setText(2, QString::fromStdString(v.material));
    item->setText(3, QString::number(v.volume, 'g', 5));
  }
}

void MainWindow::refresh_viewport() {
  if (project_.has_facets()) {
    viewport_->set_mesh(project_.mesh_buffer());
  }
}

void MainWindow::open_cad_file(const QString& path) {
  auto st = project_.import_cad(path.toStdString());
  if (st.is_err()) {
    QMessageBox::warning(this, "Import Failed",
                         QString::fromStdString(st.error().message));
    return;
  }
  project_.assign_from_cad_names();
  refresh_volume_tree();
  log_message("Imported: " + path + " (" +
              QString::number(project_.volumes().size()) + " volumes)");
  if (project_.has_geometry()) {
    on_facet();
  } else {
    refresh_viewport();
  }
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
  if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event) {
  const auto urls = event->mimeData()->urls();
  if (!urls.isEmpty()) open_cad_file(urls.first().toLocalFile());
}

void MainWindow::on_import() {
  const QString path = QFileDialog::getOpenFileName(
      this, "Import CAD File", "",
      "CAD Files (*.step *.stp *.iges *.igs *.brep *.stl *.obj *.off *.ply);;All Files (*)");
  if (!path.isEmpty()) open_cad_file(path);
}

void MainWindow::on_heal() {
  auto st = project_.heal(heal_tol_->value());
  if (st.is_err()) {
    log_message("Heal error: " + QString::fromStdString(st.error().message));
    return;
  }
  refresh_volume_tree();
  log_message("Heal complete.");
}

void MainWindow::on_imprint() {
  auto st = project_.imprint(imprint_fuzzy_->value(),
                             overlap_policy_->currentText().toStdString());
  if (st.is_err()) {
    log_message("Imprint error: " + QString::fromStdString(st.error().message));
    return;
  }
  refresh_volume_tree();
  log_message("Imprint & merge complete (" +
              QString::number(project_.surfaces().size()) + " surfaces).");
}

void MainWindow::on_assign_material() {
  const std::size_t n = project_.assign_material_by_glob(
      mat_glob_->text().toStdString(), mat_name_->text().toStdString(), true);
  refresh_volume_tree();
  log_message("Assigned '" + mat_name_->text() + "' to " +
              QString::number(n) + " volume(s).");
}

void MainWindow::on_facet() {
  if (graveyard_cb_->isChecked()) {
    project_.enable_graveyard();
  }
  auto st = project_.facet(deflection_->value(), angular_deg_->value());
  if (st.is_err()) {
    log_message("Facet error: " + QString::fromStdString(st.error().message));
    return;
  }
  refresh_viewport();
  log_message("Faceting complete (" +
              QString::number(project_.mesh_buffer().triangles.size()) +
              " triangles).");
}

void MainWindow::on_verify() {
  auto res = project_.verify(static_cast<std::size_t>(ray_samples_->value()),
                             500, /*require_materials=*/false);
  if (res.is_err()) {
    log_message("Verify error: " + QString::fromStdString(res.error().message));
    return;
  }
  refresh_viewport();  // Highlights any open edges in red
  log_message(QString::fromStdString(res.value().text_report));
}

void MainWindow::on_export_h5m() {
  const QString path = QFileDialog::getSaveFileName(
      this, "Export DAGMC .h5m", "model.h5m", "DAGMC H5M (*.h5m)");
  if (path.isEmpty()) return;
  auto st = project_.export_dagmc(path.toStdString());
  if (st.is_err()) {
    QMessageBox::warning(this, "Export Failed",
                         QString::fromStdString(st.error().message));
    return;
  }
  log_message("Exported DAGMC file: " + path);
}

void MainWindow::on_run_all() {
  if (!project_.has_geometry()) {
    on_import();
    if (!project_.has_geometry()) return;
  }
  on_heal();
  on_imprint();
  on_facet();
  on_verify();
}

}  // namespace cad2dagmc::gui
