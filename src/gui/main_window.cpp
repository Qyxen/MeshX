// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

#include <QApplication>
#include <QCloseEvent>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QTextStream>
#include <QFormLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QMenuBar>
#include <QMimeData>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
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

  connect(viewport_, &ViewportWidget::selection_changed, this,
          [this](const std::set<std::uint32_t>& sel) {
            sync_selection_to_tree(sel);
            update_properties_panel(sel);
          });
  connect(viewport_, &ViewportWidget::visibility_changed, this,
          &MainWindow::sync_visibility_to_tree);
  connect(viewport_, &ViewportWidget::assign_material_requested, this,
          [this](const std::set<std::uint32_t>& ids) {
            if (ids.empty()) return;
            bool ok = false;
            const QString mat = QInputDialog::getText(
                this, "Assign Material",
                QString("Material for %1 selected volume(s):").arg(ids.size()),
                QLineEdit::Normal, mat_name_->text(), &ok);
            if (!ok || mat.trimmed().isEmpty()) return;
            std::vector<std::uint32_t> vec(ids.begin(), ids.end());
            project_.assign_material(vec, mat.trimmed().toStdString(), true);
            refresh_volume_tree();
            refresh_viewport();
            update_properties_panel(ids);
            command_dock_->echo_command("material selected " + quote_command_arg(mat.trimmed()));
          });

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
  file_menu->addAction("Save Recipe (.yaml)...", this, &MainWindow::on_save_recipe);
  file_menu->addAction("Export Python Script (.py)...", this, &MainWindow::on_export_python);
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
  const auto& hidden = viewport_->hidden_volumes();
  volume_tree_->blockSignals(true);
  volume_tree_->clear();
  for (const auto& v : project_.volumes()) {
    auto* item = new QTreeWidgetItem(volume_tree_);
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    item->setCheckState(0, hidden.count(v.id) ? Qt::Unchecked : Qt::Checked);
    item->setText(0, QString::number(v.id));
    item->setText(1, QString::fromStdString(v.name));
    item->setText(2, QString::fromStdString(v.material));
    item->setText(3, QString::number(v.volume, 'g', 5));
  }
  volume_tree_->blockSignals(false);
  if (materials_panel_) materials_panel_->refresh(project_.volumes());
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
  last_import_path_ = path;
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
