// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

#include <QApplication>
#include <QCloseEvent>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QMimeData>
#include <QSettings>
#include <QStatusBar>

#include "cad2dagmc/gui/command_exec.hpp"
#include "cad2dagmc/gui/ui_components.hpp"

namespace cad2dagmc::gui {

namespace {
bool is_supported_cad_extension(const QString& path) {
  static const QStringList kExts = {
      "step", "stp", "iges", "igs", "brep", "h5m",
      "msh",  "vtk", "stl",  "obj", "off",  "ply"};
  return kExts.contains(QFileInfo(path).suffix().toLower());
}
}  // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
  setWindowTitle("cad2dagmc — CAD to Watertight DAGMC[*]");
  resize(1600, 900);
  setMinimumSize(1100, 700);
  setAcceptDrops(true);

  viewport_ = new ViewportWidget(this);
  setCentralWidget(viewport_);
  toast_ = new Toast(viewport_);

  setup_menus_and_toolbar();
  setup_docks();
  setup_status_bar();

  // Single source of truth for selection and visibility (GUI-2.1, GUI-3.4)
  connect(&app_state_, &AppState::selection_changed, this,
          [this](const SelectionState& sel) {
            if (!sel.surfaces.empty()) {
              const std::uint32_t sid = *sel.surfaces.begin();
              viewport_->set_selected_surface(sid);
              update_surface_properties(sid);
            } else {
              viewport_->set_selected_volumes(sel.volumes);
              sync_selection_to_tree(sel.volumes);
              update_properties_panel(sel.volumes);
            }
            update_status_badges();
          });
  connect(&app_state_, &AppState::visibility_changed, this,
          [this](const std::set<std::uint32_t>& hidden) {
            viewport_->set_hidden_volumes(hidden);
            sync_visibility_to_tree(hidden);
            apply_tree_filter();
            mark_dirty();
          });

  connect(viewport_, &ViewportWidget::selection_changed, &app_state_,
          &AppState::select_volumes);
  connect(viewport_, &ViewportWidget::surface_selected, &app_state_,
          &AppState::select_surface);
  connect(viewport_, &ViewportWidget::visibility_changed, &app_state_,
          &AppState::set_hidden);
  connect(viewport_, &ViewportWidget::cursor_world_moved, this,
          [this](bool valid, Vec3 p) {
            if (!coords_lbl_) return;
            coords_lbl_->setText(valid ? QString("  XYZ: (%1, %2, %3)  ")
                                             .arg(p.x, 0, 'f', 2)
                                             .arg(p.y, 0, 'f', 2)
                                             .arg(p.z, 0, 'f', 2)
                                       : QString("  XYZ: (—, —, —)  "));
          });
  connect(viewport_, &ViewportWidget::assign_material_requested, this, [this](const std::set<std::uint32_t>& ids) {
    if (ids.empty() || worker_) return;
    app_state_.select_volumes(ids);
    if (pipe_dock_) pipe_dock_->show();
    if (props_panel_) props_panel_->setFocus();
  });
  connect(viewport_, &ViewportWidget::pick_mode_changed, this, [this](int m) {
    if (pick_group_ && pick_group_->button(m)) {
      pick_group_->blockSignals(true); pick_group_->button(m)->setChecked(true); pick_group_->blockSignals(false);
    }
    update_status_badges();
  });
  connect(viewport_, &ViewportWidget::import_requested, this, &MainWindow::on_import);
  connect(viewport_, &ViewportWidget::open_project_requested, this, &MainWindow::on_open_project);
  connect(viewport_, &ViewportWidget::recent_file_requested, this, &MainWindow::open_cad_file);

  QSettings settings("cad2dagmc", "cad2dagmc-gui");
  apply_theme(settings.value("theme", "light").toString() == "dark" ? ThemeMode::Dark : ThemeMode::Light);
  if (settings.contains("geometry")) restoreGeometry(settings.value("geometry").toByteArray());
  if (settings.contains("windowState_v8")) restoreState(settings.value("windowState_v8").toByteArray());
  else reset_workspace_layout();
  refresh_volume_tree();
  refresh_pipeline_cards();
  update_status_badges();
}

MainWindow::~MainWindow() {
  if (worker_) {
    worker_->request_cancel();
    worker_->wait();
  }
}

void MainWindow::closeEvent(QCloseEvent* event) {
  if (isWindowModified() && !qApp->platformName().contains("offscreen")) {
    const auto ans = QMessageBox::question(
        this, "Unsaved Project Changes",
        "Save changes to the current project before closing?",
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (ans == QMessageBox::Cancel) {
      event->ignore();
      return;
    }
    if (ans == QMessageBox::Save) on_save_project();
  }
  QSettings settings("cad2dagmc", "cad2dagmc-gui");
  settings.setValue("theme", theme_ == ThemeMode::Dark ? "dark" : "light");
  settings.setValue("geometry", saveGeometry());
  settings.setValue("windowState_v8", saveState());
  QMainWindow::closeEvent(event);
}

void MainWindow::refresh_snapshot() {
  snapshot_.volumes = project_.volumes();
  snapshot_.surfaces = project_.surfaces();
  snapshot_.vol_mesh_sizes = project_.volume_mesh_sizes();
  snapshot_.surf_mesh_sizes = project_.surface_mesh_sizes();
  snapshot_.has_geometry = project_.has_geometry();
  snapshot_.has_facets = project_.has_facets();
  snapshot_.triangle_count =
      snapshot_.has_facets ? project_.mesh_buffer().triangles.size() : 0;
  snapshot_.tet_count = snapshot_.has_facets ? project_.tetrahedra_count() : 0;
  ++snapshot_.revision;
  if (props_panel_) props_panel_->set_project_summary(snapshot_);
  rebuild_override_chips();
  refresh_pipeline_cards();
  update_status_badges();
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

void MainWindow::set_busy(bool busy, const QString& label, bool cancellable, bool determinate) {
  act_import_->setEnabled(!busy);
  act_open_proj_->setEnabled(!busy);
  act_save_proj_->setEnabled(!busy);
  act_save_proj_as_->setEnabled(!busy);
  act_run_->setEnabled(!busy);
  act_verify_->setEnabled(!busy);
  act_export_->setEnabled(!busy);
  act_cancel_->setEnabled(busy && cancellable);
  progress_bar_->setVisible(busy);
  cancel_btn_->setVisible(busy && cancellable);
  progress_bar_->setRange(0, (!busy || determinate) ? 100 : 0);
  if (busy && determinate) progress_bar_->setValue(0);
  show_status_text(busy ? label : "Ready");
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
            if (!msg.isEmpty()) show_status_text(msg);
          });
  connect(worker_, &PipelineWorker::finished_status, this,
          [this, on_done = std::move(on_done)](bool ok, const QString& err) {
            worker_->deleteLater();
            worker_ = nullptr;
            set_busy(false);
            refresh_snapshot();
            on_done(ok, err);
            refresh_pipeline_cards();
            if (ok) run_next_queued_command();
            else pending_commands_.clear();
          });
  worker_->start();
}

void MainWindow::enqueue_commands(const QStringList& commands) {
  pending_commands_.append(commands);
  if (!worker_) run_next_queued_command();
}

void MainWindow::run_next_queued_command() {
  while (!worker_ && !pending_commands_.isEmpty()) {
    execute_command(pending_commands_.takeFirst(), false);
  }
}

void MainWindow::open_cad_file(const QString& path) {
  if (!is_supported_cad_extension(path)) {
    command_dock_->log_error("Unsupported file extension: " + path);
    return;
  }
  last_import_path_ = path;
  add_recent_file(path);
  const QString cmd = "import " + quote_command_arg(path);
  on_step_started(pipeline_state_, StepId::Import);
  refresh_pipeline_cards();
  auto timer = std::make_shared<QElapsedTimer>();
  timer->start();
  run_async_task(
      "Importing " + path + "...",
      [this, p = path.toStdString()](ProgressSink, CancelToken) -> Status {
        return project_.import_cad(p);
      },
      [this, path, cmd, timer](bool ok, const QString& err) {
        const double secs = static_cast<double>(timer->elapsed()) / 1000.0;
        if (!ok) {
          on_step_finished(pipeline_state_, StepId::Import, false, secs, err.toStdString());
          command_dock_->log_error("Import failed: " + err);
          command_dock_->echo_command(cmd, false);
          return;
        }
        project_.assign_from_cad_names();
        watertight_state_ = -1;
        issue_entities_.clear();
        mark_dirty();
        refresh_snapshot();
        on_step_finished(pipeline_state_, StepId::Import, true, secs,
                         std::to_string(snapshot_.volumes.size()) + " volume(s), " +
                             std::to_string(snapshot_.surfaces.size()) + " surface(s)");
        refresh_volume_tree();
        command_dock_->echo_command(cmd, true);
        command_dock_->log_info(QString("Imported %1 (%2 volumes)")
                                    .arg(path).arg(snapshot_.volumes.size()));
        show_status_text(QString("Loaded %1 volume(s)").arg(snapshot_.volumes.size()));
        if (snapshot_.has_geometry) {
          next_facet_is_preview_ = true;
          pending_commands_.prepend("facet");
        } else {
          on_step_finished(pipeline_state_, StepId::Facet, true, 0.0,
                           std::to_string(snapshot_.triangle_count) + " tris (mesh)", false, false);
          refresh_viewport(/*fit_camera=*/true);
        }
      });
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
  for (const QUrl& u : event->mimeData()->urls()) {
    if (is_supported_cad_extension(u.toLocalFile())) {
      event->acceptProposedAction();
      return;
    }
  }
}

void MainWindow::dropEvent(QDropEvent* event) {
  QStringList cmds;
  for (const QUrl& u : event->mimeData()->urls()) {
    const QString f = u.toLocalFile();
    if (is_supported_cad_extension(f)) cmds.append("import " + quote_command_arg(f));
  }
  if (!cmds.isEmpty()) enqueue_commands(cmds);
}

void MainWindow::on_import() {
  const QStringList paths = open_files_dialog(
      this, "Import CAD, Mesh, or DAGMC File(s)",
      "All Supported (*.step *.stp *.iges *.igs *.brep *.h5m *.msh *.vtk *.stl *.obj *.off *.ply);;"
      "CAD B-Rep (*.step *.stp *.iges *.igs *.brep);;"
      "Mesh & DAGMC (*.h5m *.msh *.vtk *.stl *.obj *.off *.ply);;All Files (*)");
  QStringList cmds;
  for (const QString& p : paths) cmds.append("import " + quote_command_arg(p));
  if (!cmds.isEmpty()) enqueue_commands(cmds);
}

void MainWindow::on_export_volume_mesh() {
  const QString path = save_file_dialog(
      this, "Export Conformal 3D Volume Mesh", "model.msh",
      "Gmsh Mesh (*.msh);;VTK Unstructured Grid (*.vtk)");
  if (path.isEmpty()) return;
  execute_command("exportmesh " + quote_command_arg(path), false);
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
