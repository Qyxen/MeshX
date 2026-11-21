// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

#include <QApplication>
#include <QCloseEvent>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QMenuBar>
#include <QMimeData>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>

#include "cad2dagmc/gui/command_exec.hpp"
#include "cad2dagmc/gui/icons.hpp"

namespace cad2dagmc::gui {

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
  setWindowTitle("cad2dagmc — CAD to Watertight DAGMC");
  resize(1360, 840);
  setAcceptDrops(true);

  viewport_ = new ViewportWidget(this);
  setCentralWidget(viewport_);

  setup_menus_and_toolbar();
  setup_docks();
  setup_status_bar();

  QSettings settings("cad2dagmc", "cad2dagmc-gui");
  const QString saved_theme = settings.value("theme", "light").toString();
  apply_theme(saved_theme == "dark" ? ThemeMode::Dark : ThemeMode::Light);
  if (settings.contains("geometry")) {
    restoreGeometry(settings.value("geometry").toByteArray());
  }
  if (settings.contains("windowState")) {
    restoreState(settings.value("windowState").toByteArray());
  }

  statusBar()->showMessage("Ready — drop a CAD file, click Import, or type 'help' in Command Line");
}

MainWindow::~MainWindow() {
  if (worker_) {
    worker_->request_cancel();
    worker_->wait();
  }
}

void MainWindow::closeEvent(QCloseEvent* event) {
  QSettings settings("cad2dagmc", "cad2dagmc-gui");
  settings.setValue("theme", theme_ == ThemeMode::Dark ? "dark" : "light");
  settings.setValue("geometry", saveGeometry());
  settings.setValue("windowState", saveState());
  QMainWindow::closeEvent(event);
}

void MainWindow::setup_menus_and_toolbar() {
  QToolBar* tb = addToolBar("Main");
  tb->setObjectName("MainToolBar");
  tb->setMovable(false);
  tb->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

  act_import_ = tb->addAction("Import");
  connect(act_import_, &QAction::triggered, this, &MainWindow::on_import);

  act_run_ = tb->addAction("Run All");
  connect(act_run_, &QAction::triggered, this, &MainWindow::on_run_all);

  act_verify_ = tb->addAction("Verify");
  connect(act_verify_, &QAction::triggered, this, &MainWindow::on_verify);

  act_export_ = tb->addAction("Export .h5m");
  connect(act_export_, &QAction::triggered, this, &MainWindow::on_export_h5m);

  tb->addSeparator();
  act_fit_ = tb->addAction("Fit View");
  connect(act_fit_, &QAction::triggered, this, [this] {
    viewport_->fit_view();
    command_dock_->echo_command("fit");
  });

  act_wire_ = tb->addAction("Wireframe");
  act_wire_->setCheckable(true);
  connect(act_wire_, &QAction::toggled, this, [this](bool on) {
    viewport_->set_wireframe(on);
    command_dock_->echo_command(on ? "wireframe on" : "wireframe off");
  });

  act_xray_ = tb->addAction("X-Ray");
  act_xray_->setCheckable(true);
  connect(act_xray_, &QAction::toggled, this, [this](bool on) {
    viewport_->set_xray(on);
    command_dock_->echo_command(on ? "xray on" : "xray off");
  });

  tb->addSeparator();
  act_theme_ = tb->addAction("Dark Mode");
  connect(act_theme_, &QAction::triggered, this, &MainWindow::on_toggle_theme);

  QMenu* file_menu = menuBar()->addMenu("&File");
  file_menu->addAction(act_import_);
  file_menu->addAction(act_export_);
  file_menu->addSeparator();
  file_menu->addAction("Quit", this, &QWidget::close);

  QMenu* view_menu = menuBar()->addMenu("&View");
  view_menu->addAction(act_fit_);
  view_menu->addAction("Isometric", this, [this] { execute_command("view iso", false); });
  view_menu->addAction("Front (+X)", this, [this] { execute_command("view front", false); });
  view_menu->addAction("Top (+Z)", this, [this] { execute_command("view top", false); });
  view_menu->addSeparator();
  view_menu->addAction(act_theme_);
}

void MainWindow::setup_docks() {
  // Left Dock: Model Tree
  auto* tree_dock = new QDockWidget("Model Tree", this);
  tree_dock->setObjectName("ModelTreeDock");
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
              execute_command("material id " + item->text(0) + " " +
                                  quote_command_arg(mat),
                              false);
            }
          });
  tree_lay->addWidget(tree_filter_);
  tree_lay->addWidget(volume_tree_);
  tree_dock->setWidget(tree_panel);
  addDockWidget(Qt::LeftDockWidgetArea, tree_dock);

  // Right Dock: Pipeline Stepper
  auto* pipe_dock = new QDockWidget("Pipeline", this);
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
  graveyard_cb_ = new QCheckBox("Add Graveyard shell", mat_box);
  mat_form->addRow("Glob:", mat_glob_);
  mat_form->addRow("Material:", mat_name_);
  mat_form->addRow(btn_mat);
  mat_form->addRow(graveyard_cb_);
  lay->addWidget(mat_box);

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
  ver_form->addRow("Ray samples:", ray_samples_);
  ver_form->addRow(btn_ver);
  ver_form->addRow(btn_exp);
  lay->addWidget(ver_box);

  lay->addStretch();
  scroll->setWidget(panel);
  pipe_dock->setWidget(scroll);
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

void MainWindow::setup_status_bar() {
  progress_bar_ = new QProgressBar(this);
  progress_bar_->setRange(0, 100);
  progress_bar_->setFixedWidth(180);
  progress_bar_->setVisible(false);

  cancel_btn_ = new QToolButton(this);
  cancel_btn_->setText("Cancel");
  cancel_btn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  cancel_btn_->setVisible(false);
  connect(cancel_btn_, &QToolButton::clicked, this, [this] {
    if (worker_) {
      worker_->request_cancel();
      statusBar()->showMessage("Cancelling operation...");
    }
  });

  statusBar()->addPermanentWidget(progress_bar_);
  statusBar()->addPermanentWidget(cancel_btn_);
}

void MainWindow::apply_theme(ThemeMode mode) {
  theme_ = mode;
  qApp->setStyleSheet(build_stylesheet(mode));
  viewport_->set_dark_theme(mode == ThemeMode::Dark);
  act_theme_->setText(mode == ThemeMode::Dark ? "Light Mode" : "Dark Mode");
  refresh_icons();
}

void MainWindow::refresh_icons() {
  const QColor col = icon_color_for_theme(theme_);
  setWindowIcon(make_icon(IconId::AppLogo, col, 32));
  act_import_->setIcon(make_icon(IconId::Import, col));
  act_run_->setIcon(make_icon(IconId::RunAll, col));
  act_verify_->setIcon(make_icon(IconId::Verify, col));
  act_export_->setIcon(make_icon(IconId::Export, col));
  act_fit_->setIcon(make_icon(IconId::FitView, col));
  act_wire_->setIcon(make_icon(IconId::Wireframe, col));
  act_xray_->setIcon(make_icon(IconId::XRay, col));
  act_theme_->setIcon(make_icon(IconId::ThemeToggle, col));
  cancel_btn_->setIcon(make_icon(IconId::Cancel, col, 16));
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
    viewport_->set_scene(project_.mesh_buffer(), project_.volumes(),
                         project_.surfaces());
  }
}

void MainWindow::set_busy(bool busy, const QString& label) {
  act_import_->setEnabled(!busy);
  act_run_->setEnabled(!busy);
  act_verify_->setEnabled(!busy);
  act_export_->setEnabled(!busy);
  progress_bar_->setVisible(busy);
  cancel_btn_->setVisible(busy);
  if (busy) {
    progress_bar_->setValue(0);
    statusBar()->showMessage(label);
  }
}

void MainWindow::run_async_task(const QString& label,
                                PipelineWorker::TaskFn task,
                                std::function<void(bool, const QString&)> on_done) {
  if (worker_) {
    command_dock_->log_error("Another operation is already running.");
    return;
  }
  set_busy(true, label);
  worker_ = new PipelineWorker(std::move(task), this);
  connect(worker_, &PipelineWorker::progress_changed, this,
          [this](int pct, const QString& msg) {
            progress_bar_->setValue(pct);
            if (!msg.isEmpty()) statusBar()->showMessage(msg);
          });
  connect(worker_, &PipelineWorker::finished_status, this,
          [this, on_done = std::move(on_done)](bool ok, const QString& err) {
            worker_->deleteLater();
            worker_ = nullptr;
            set_busy(false);
            on_done(ok, err);
            if (ok) {
              run_next_queued_command();
            } else {
              pending_commands_.clear();
            }
          });
  worker_->start();
}

void MainWindow::enqueue_commands(const QStringList& commands) {
  pending_commands_.append(commands);
  if (!worker_) run_next_queued_command();
}

void MainWindow::run_next_queued_command() {
  while (!worker_ && !pending_commands_.isEmpty()) {
    const QString next = pending_commands_.takeFirst();
    execute_command(next, false);
  }
}

void MainWindow::open_cad_file(const QString& path) {
  const QString cmd = "import " + quote_command_arg(path);
  run_async_task(
      "Importing " + path + "...",
      [this, p = path.toStdString()](ProgressSink, CancelToken) -> Status {
        return project_.import_cad(p);
      },
      [this, path, cmd](bool ok, const QString& err) {
        if (!ok) {
          command_dock_->log_error("Import failed: " + err);
          command_dock_->echo_command(cmd, false);
          return;
        }
        project_.assign_from_cad_names();
        refresh_volume_tree();
        command_dock_->echo_command(cmd, true);
        command_dock_->log_info("Imported " + path + " (" +
                                QString::number(project_.volumes().size()) +
                                " volumes)");
        statusBar()->showMessage("Imported " + path, 4000);
        if (project_.has_geometry()) {
          pending_commands_.prepend("facet");
        } else {
          refresh_viewport();
        }
      });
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
  execute_command("heal " + QString::number(heal_tol_->value(), 'g', 8), false);
}

void MainWindow::on_imprint() {
  execute_command("imprint " + QString::number(imprint_fuzzy_->value(), 'g', 8) +
                      " " + overlap_policy_->currentText(),
                  false);
}

void MainWindow::on_assign_material() {
  execute_command("material " + quote_command_arg(mat_glob_->text()) + " " +
                      quote_command_arg(mat_name_->text()),
                  false);
}

void MainWindow::on_facet() {
  if (graveyard_cb_->isChecked()) project_.enable_graveyard();
  execute_command("facet " + QString::number(deflection_->value(), 'g', 6) +
                      " " + QString::number(angular_deg_->value(), 'g', 4),
                  false);
}

void MainWindow::on_verify() {
  execute_command("verify " + QString::number(ray_samples_->value()), false);
}

void MainWindow::on_export_h5m() {
  const QString path = QFileDialog::getSaveFileName(
      this, "Export DAGMC .h5m", "model.h5m", "DAGMC H5M (*.h5m)");
  if (!path.isEmpty()) {
    execute_command("export " + quote_command_arg(path), false);
  }
}

void MainWindow::on_run_all() {
  if (!project_.has_geometry()) {
    on_import();
    return;
  }
  execute_command("run_all", false);
}

void MainWindow::on_toggle_theme() {
  execute_command(theme_ == ThemeMode::Light ? "theme dark" : "theme light", false);
}

}  // namespace cad2dagmc::gui
