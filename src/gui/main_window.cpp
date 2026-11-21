// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMimeData>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QStatusBar>
#include <QTextStream>
#include <QToolBar>
#include <QVBoxLayout>

#include "cad2dagmc/gui/command_exec.hpp"
#include "cad2dagmc/gui/icons.hpp"

namespace cad2dagmc::gui {

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
  setWindowTitle("cad2dagmc — CAD to Watertight DAGMC");
  resize(1600, 900);
  setMinimumSize(1100, 700);
  setAcceptDrops(true);

  viewport_ = new ViewportWidget(this);
  setCentralWidget(viewport_);
  toast_ = new Toast(viewport_);

  setup_menus_and_toolbar();
  setup_docks();
  setup_status_bar();

  connect(viewport_, &ViewportWidget::selection_changed, this,
          [this](const std::set<std::uint32_t>& sel) {
            sync_selection_to_tree(sel);
            update_properties_panel(sel);
          });
  connect(viewport_, &ViewportWidget::surface_selected, this,
          &MainWindow::update_surface_properties);
  connect(viewport_, &ViewportWidget::cursor_world_moved, this,
          [this](bool valid, Vec3 p) {
            if (!coords_lbl_) return;
            if (valid) {
              coords_lbl_->setText(QString("  XYZ: (%1, %2, %3)  ")
                                       .arg(p.x, 0, 'f', 2)
                                       .arg(p.y, 0, 'f', 2)
                                       .arg(p.z, 0, 'f', 2));
            } else {
              coords_lbl_->setText("  XYZ: (—, —, —)  ");
            }
          });
  connect(viewport_, &ViewportWidget::visibility_changed, this,
          &MainWindow::sync_visibility_to_tree);
  connect(viewport_, &ViewportWidget::assign_material_requested, this,
          [this](const std::set<std::uint32_t>& ids) {
            if (ids.empty() || worker_) return;
            bool ok = false;
            const QString mat = QInputDialog::getText(
                this, "Assign Material",
                QString("Material for %1 selected volume(s) (<=27 chars):").arg(ids.size()),
                QLineEdit::Normal, "", &ok);
            const QString trimmed = mat.trimmed();
            if (!ok || trimmed.isEmpty() || trimmed.toUtf8().size() > 27) return;
            std::vector<std::uint32_t> vec(ids.begin(), ids.end());
            project_.assign_material(vec, trimmed.toStdString(), true);
            refresh_snapshot();
            refresh_volume_tree();
            refresh_viewport_colors();
            update_properties_panel(ids);
            command_dock_->echo_command("material selected " + quote_command_arg(trimmed));
          });

  QSettings settings("cad2dagmc", "cad2dagmc-gui");
  const QString saved_theme = settings.value("theme", "light").toString();
  apply_theme(saved_theme == "dark" ? ThemeMode::Dark : ThemeMode::Light);
  if (settings.contains("geometry")) {
    restoreGeometry(settings.value("geometry").toByteArray());
  }
  if (settings.contains("windowState")) {
    restoreState(settings.value("windowState").toByteArray());
  } else {
    resizeDocks({tree_dock_, pipe_dock_}, {270, 330}, Qt::Horizontal);
    cmd_dock_->hide();  // Collapsed by default; F12 toggles, auto-opens on error/verify
  }

  statusBar()->showMessage("Ready — drop a CAD/H5M/VTK/STL file, click Import (Ctrl+I), or press F12 for Console");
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
  // Shared QActions with real keyboard shortcuts (GUI-0.9)
  act_import_ = new QAction("Import CAD / Mesh...", this);
  act_import_->setShortcut(QKeySequence("Ctrl+I"));
  connect(act_import_, &QAction::triggered, this, &MainWindow::on_import);
  act_run_ = new QAction("Run All Pipeline", this);
  act_run_->setShortcut(QKeySequence(Qt::Key_F5));
  connect(act_run_, &QAction::triggered, this, &MainWindow::on_run_all);
  act_verify_ = new QAction("Verify Watertightness", this);
  act_verify_->setShortcut(QKeySequence(Qt::Key_F7));
  connect(act_verify_, &QAction::triggered, this, &MainWindow::on_verify);
  act_export_ = new QAction("Export .h5m...", this);
  act_export_->setShortcut(QKeySequence("Ctrl+E"));
  connect(act_export_, &QAction::triggered, this, &MainWindow::on_export_h5m);
  act_fit_ = new QAction("Fit View", this);
  act_fit_->setShortcut(QKeySequence(Qt::Key_F));
  connect(act_fit_, &QAction::triggered, this, [this] {
    viewport_->fit_view();
    command_dock_->echo_command("fit");
  });
  act_wire_ = new QAction("Wireframe", this);
  act_wire_->setCheckable(true);
  connect(act_wire_, &QAction::toggled, this, [this](bool on) {
    viewport_->set_wireframe(on);
    command_dock_->echo_command(on ? "wireframe on" : "wireframe off");
  });
  act_xray_ = new QAction("X-Ray", this);
  act_xray_->setCheckable(true);
  connect(act_xray_, &QAction::toggled, this, [this](bool on) {
    viewport_->set_xray(on);
    command_dock_->echo_command(on ? "xray on" : "xray off");
  });
  act_theme_ = new QAction("Dark Mode", this);
  connect(act_theme_, &QAction::triggered, this, &MainWindow::on_toggle_theme);

  // Tabbed Command Ribbon inside a locked top toolbar
  QToolBar* tb = addToolBar("Command Ribbon");
  tb->setObjectName("MainToolBar");
  tb->setMovable(false);
  tb->setFloatable(false);
  tb->layout()->setContentsMargins(0, 0, 0, 0);
  ribbon_ = new RibbonBar(tb);
  tb->addWidget(ribbon_);

  connect(ribbon_, &RibbonBar::import_clicked, this, &MainWindow::on_import);
  connect(ribbon_, &RibbonBar::export_clicked, this, &MainWindow::on_export_h5m);
  connect(ribbon_, &RibbonBar::save_recipe_clicked, this, &MainWindow::on_save_recipe);
  connect(ribbon_, &RibbonBar::export_python_clicked, this, &MainWindow::on_export_python);
  connect(ribbon_, &RibbonBar::run_all_clicked, this, &MainWindow::on_run_all);
  connect(ribbon_, &RibbonBar::heal_clicked, this, &MainWindow::on_heal);
  connect(ribbon_, &RibbonBar::imprint_clicked, this, &MainWindow::on_imprint);
  connect(ribbon_, &RibbonBar::facet_clicked, this, &MainWindow::on_facet);
  connect(ribbon_, &RibbonBar::verify_clicked, this, &MainWindow::on_verify);
  connect(ribbon_, &RibbonBar::preset_clicked, this, [this](int idx) {
    const auto p = facet_preset_values(idx);
    deflection_->setValue(p.deflection);
    angular_deg_->setValue(p.angular_deg);
    on_facet();
  });
  connect(ribbon_, &RibbonBar::clear_mesh_overrides_clicked, this,
          [this] { execute_command("meshsize clear", false); });
  connect(ribbon_, &RibbonBar::auto_assign_materials_clicked, this, [this] {
    if (worker_) return;
    project_.assign_from_cad_names();
    refresh_snapshot();
    refresh_volume_tree();
    refresh_viewport_colors();
  });
  connect(ribbon_, &RibbonBar::color_by_clicked, this, [this](int m) {
    viewport_->set_color_by(static_cast<ColorByMode>(m));
  });
  connect(ribbon_, &RibbonBar::graveyard_toggled, this, [this](bool on) {
    graveyard_cb_->setChecked(on);
  });
  connect(ribbon_, &RibbonBar::fit_clicked, act_fit_, &QAction::trigger);
  connect(ribbon_, &RibbonBar::render_mode_clicked, this, [this](int m) {
    viewport_->set_render_mode(static_cast<RenderMode>(m));
  });
  connect(ribbon_, &RibbonBar::standard_view_clicked, viewport_,
          &ViewportWidget::set_standard_view);
  connect(ribbon_, &RibbonBar::pick_mode_changed, this, [this](int m) {
    viewport_->set_pick_mode(static_cast<PickMode>(m));
    if (mode_lbl_) {
      const char* names[3] = {"Mode: Volume", "Mode: Surface", "Mode: Measure"};
      mode_lbl_->setText(QString("  %1  ").arg(names[m % 3]));
    }
  });
  connect(ribbon_, &RibbonBar::clear_measure_clicked, viewport_,
          &ViewportWidget::clear_measurement);
  connect(ribbon_, &RibbonBar::theme_toggled, this, &MainWindow::on_toggle_theme);

  QMenu* file_menu = menuBar()->addMenu("&File");
  file_menu->addAction(act_import_);
  file_menu->addAction(act_export_);
  file_menu->addSeparator();
  file_menu->addAction("Save Recipe (.yaml)...", this, &MainWindow::on_save_recipe);
  file_menu->addAction("Export Python Script (.py)...", this, &MainWindow::on_export_python);
  file_menu->addSeparator();
  file_menu->addAction("Quit", QKeySequence::Quit, this, &QWidget::close);

  QMenu* view_menu = menuBar()->addMenu("&View");
  view_menu->addAction(act_fit_);
  view_menu->addAction("Isometric", this, [this] { execute_command("view iso", false); });
  view_menu->addAction("Front (+X)", this, [this] { execute_command("view front", false); });
  view_menu->addAction("Right (+Y)", this, [this] { execute_command("view right", false); });
  view_menu->addAction("Top (+Z)", this, [this] { execute_command("view top", false); });
  view_menu->addSeparator();
  view_menu->addAction("Toggle Explorer", QKeySequence("Ctrl+B"), this, [this] {
    if (tree_dock_) tree_dock_->setVisible(!tree_dock_->isVisible());
  });
  view_menu->addAction("Focus Explorer Search", QKeySequence("Ctrl+F"), this, [this] {
    if (tree_dock_) tree_dock_->show();
    if (tree_filter_) tree_filter_->setFocus();
  });
  view_menu->addAction("Toggle Console", QKeySequence(Qt::Key_F12), this, [this] {
    if (cmd_dock_) cmd_dock_->setVisible(!cmd_dock_->isVisible());
  });
  view_menu->addSeparator();
  view_menu->addAction(act_theme_);

  QMenu* pipe_menu = menuBar()->addMenu("&Pipeline");
  pipe_menu->addAction("1. Heal Geometry", this, &MainWindow::on_heal);
  pipe_menu->addAction("2. Imprint && Merge", this, &MainWindow::on_imprint);
  pipe_menu->addAction("3. Facet Geometry", this, &MainWindow::on_facet);
  pipe_menu->addAction(act_verify_);
  pipe_menu->addSeparator();
  pipe_menu->addAction(act_run_);

  QMenu* help_menu = menuBar()->addMenu("&Help");
  help_menu->addAction("Command Reference", QKeySequence(Qt::Key_F1), this, [this] {
    if (cmd_dock_) cmd_dock_->show();
    execute_command("help", false);
  });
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

  auto* console_btn = new QToolButton(this);
  console_btn->setText("Console (F12)");
  console_btn->setToolTip("Expand or collapse the bottom Command Line & Diagnostics dock (F12)");
  connect(console_btn, &QToolButton::clicked, this, [this] {
    if (cmd_dock_) cmd_dock_->setVisible(!cmd_dock_->isVisible());
  });
  statusBar()->addWidget(console_btn);

  coords_lbl_ = new QLabel("  XYZ: (—, —, —)  ", this);
  coords_lbl_->setProperty("role", "mono");
  mode_lbl_ = new QLabel("  Mode: Volume  ", this);
  mode_lbl_->setProperty("role", "accent");
  auto* units_lbl = new QLabel("  Units: cm  ", this);
  units_lbl->setProperty("role", "muted");
  statusBar()->addPermanentWidget(coords_lbl_);
  statusBar()->addPermanentWidget(mode_lbl_);
  statusBar()->addPermanentWidget(units_lbl);
  statusBar()->addPermanentWidget(progress_bar_);
  statusBar()->addPermanentWidget(cancel_btn_);
}

void MainWindow::apply_theme(ThemeMode mode) {
  theme_ = mode;
  apply_application_theme(mode);
  viewport_->set_dark_theme(mode == ThemeMode::Dark);
  act_theme_->setText(mode == ThemeMode::Dark ? "Light Mode" : "Dark Mode");
  refresh_icons();
  if (materials_panel_) materials_panel_->refresh(snapshot_.volumes);
}

void MainWindow::refresh_icons() {
  const QColor col = icon_color_for_theme(theme_);
  setWindowIcon(make_icon(IconId::AppLogo, col, 32));
  if (ribbon_) ribbon_->refresh_icons(col, theme_ == ThemeMode::Dark);
  cancel_btn_->setIcon(make_icon(IconId::Cancel, col, 16));
}

void MainWindow::refresh_snapshot() {
  snapshot_.volumes = project_.volumes();
  snapshot_.surfaces = project_.surfaces();
  snapshot_.vol_mesh_sizes = project_.volume_mesh_sizes();
  snapshot_.surf_mesh_sizes = project_.surface_mesh_sizes();
  snapshot_.has_geometry = project_.has_geometry();
  snapshot_.has_facets = project_.has_facets();
  ++snapshot_.revision;
  if (local_override_lbl_) {
    const std::size_t n =
        snapshot_.vol_mesh_sizes.size() + snapshot_.surf_mesh_sizes.size();
    local_override_lbl_->setText(
        QString("%1 active override(s) — edit in Inspector").arg(n));
  }
}

void MainWindow::refresh_viewport(bool fit_camera) {
  if (snapshot_.has_facets) {
    viewport_->set_scene(project_.mesh_buffer(), snapshot_.volumes,
                         snapshot_.surfaces, fit_camera);
  }
}

void MainWindow::refresh_viewport_colors() {
  if (snapshot_.has_facets) {
    viewport_->update_attributes(snapshot_.volumes, snapshot_.surfaces);
  }
}

void MainWindow::set_busy(bool busy,
                          const QString& label,
                          bool cancellable,
                          bool determinate) {
  act_import_->setEnabled(!busy);
  act_run_->setEnabled(!busy);
  act_verify_->setEnabled(!busy);
  act_export_->setEnabled(!busy);
  if (ribbon_) ribbon_->set_busy(busy);
  progress_bar_->setVisible(busy);
  cancel_btn_->setVisible(busy && cancellable);
  if (busy) {
    if (determinate) {
      progress_bar_->setRange(0, 100);
      progress_bar_->setValue(0);
    } else {
      progress_bar_->setRange(0, 0);  // Honest indeterminate animation
    }
    statusBar()->showMessage(label);
  } else {
    progress_bar_->setRange(0, 100);
  }
}

void MainWindow::run_async_task(const QString& label,
                                PipelineWorker::TaskFn task,
                                std::function<void(bool, const QString&)> on_done,
                                bool cancellable,
                                bool determinate) {
  if (worker_) {
    command_dock_->log_error("Another operation is already running.");
    return;
  }
  set_busy(true, label, cancellable, determinate);
  worker_ = new PipelineWorker(std::move(task), this);
  connect(worker_, &PipelineWorker::progress_changed, this,
          [this](int pct, const QString& msg) {
            if (progress_bar_->maximum() > 0) progress_bar_->setValue(pct);
            if (!msg.isEmpty()) statusBar()->showMessage(msg);
          });
  connect(worker_, &PipelineWorker::finished_status, this,
          [this, on_done = std::move(on_done)](bool ok, const QString& err) {
            worker_->deleteLater();
            worker_ = nullptr;
            set_busy(false);
            refresh_snapshot();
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
        refresh_snapshot();
        refresh_volume_tree();
        command_dock_->echo_command(cmd, true);
        command_dock_->log_info("Imported " + path + " (" +
                                QString::number(snapshot_.volumes.size()) +
                                " volumes)");
        statusBar()->showMessage("Imported " + path, 4000);
        if (snapshot_.has_geometry) {
          pending_commands_.prepend("facet");
        } else {
          refresh_viewport(/*fit_camera=*/true);
        }
      },
      /*cancellable=*/false, /*determinate=*/false);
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
      this, "Import CAD, Mesh, or DAGMC File", "",
      "All Supported (*.step *.stp *.iges *.igs *.brep *.h5m *.vtk *.stl *.obj *.off *.ply);;"
      "CAD B-Rep (*.step *.stp *.iges *.igs *.brep);;"
      "Mesh & DAGMC (*.h5m *.vtk *.stl *.obj *.off *.ply);;All Files (*)");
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

void MainWindow::on_facet() {
  if (graveyard_cb_->isChecked()) {
    execute_command(
        QString("graveyard %1 %2").arg(graveyard_margin_).arg(graveyard_thickness_), false);
  }
  execute_command("facet " + QString::number(deflection_->value(), 'g', 6) + " " +
                      QString::number(angular_deg_->value(), 'g', 4) + " " +
                      QString::number(min_mesh_size_->value(), 'g', 6) + " " +
                      QString::number(max_mesh_size_->value(), 'g', 6),
                  false);
}

void MainWindow::on_verify() {
  execute_command("verify " + QString::number(ray_samples_->value()), false);
}

void MainWindow::on_run_all() {
  if (!snapshot_.has_geometry) {
    on_import();
    return;
  }
  execute_command("run_all", false);
}

void MainWindow::on_toggle_theme() {
  execute_command(theme_ == ThemeMode::Light ? "theme dark" : "theme light", false);
}

}  // namespace cad2dagmc::gui
