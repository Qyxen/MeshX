// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QStatusBar>
#include <QToolBar>
#include <QUndoCommand>
#include <QWidget>

#include "cad2dagmc/gui/command_exec.hpp"
#include "cad2dagmc/gui/icons.hpp"
#include "cad2dagmc/gui/viewport_hud.hpp"

namespace cad2dagmc::gui {

void MainWindow::setup_menus_and_toolbar() {
  auto make_act = [this](const QString& text, const QString& key, const QString& tip) {
    auto* a = new QAction(text, this);
    if (!key.isEmpty()) a->setShortcut(QKeySequence(key));
    a->setToolTip(key.isEmpty() ? tip : QString("%1 (%2)").arg(tip, key));
    return a;
  };

  act_import_ = make_act("Import", "Ctrl+I", "Import STEP, IGES, BREP, H5M, VTK, or STL");
  connect(act_import_, &QAction::triggered, this, &MainWindow::on_import);
  act_open_proj_ = make_act("Open", "Ctrl+O", "Open a saved .cad2dagmc project folder");
  connect(act_open_proj_, &QAction::triggered, this, &MainWindow::on_open_project);
  act_save_proj_ = make_act("Save", "Ctrl+S", "Save current project state and settings");
  connect(act_save_proj_, &QAction::triggered, this, &MainWindow::on_save_project);
  act_save_proj_as_ = make_act("Save Project As...", "Ctrl+Shift+S", "Save project to a new folder");
  connect(act_save_proj_as_, &QAction::triggered, this, &MainWindow::on_save_project_as);

  act_undo_ = undo_stack_.createUndoAction(this, tr("Undo"));
  act_undo_->setShortcut(QKeySequence::Undo);
  act_redo_ = undo_stack_.createRedoAction(this, tr("Redo"));
  act_redo_->setShortcut(QKeySequence::Redo);

  act_run_ = make_act("Run All", "F5", "Run Heal -> Imprint -> Facet -> Verify");
  connect(act_run_, &QAction::triggered, this, &MainWindow::on_run_all);
  act_verify_ = make_act("Verify", "F7", "Run watertight, overlap, and ray verification");
  connect(act_verify_, &QAction::triggered, this, &MainWindow::on_verify);
  act_export_ = make_act("Export .h5m", "Ctrl+E", "Export watertight DAGMC .h5m model");
  connect(act_export_, &QAction::triggered, this, &MainWindow::on_export_h5m);
  act_cancel_ = make_act("Cancel Operation", "", "Cancel the running pipeline step");
  act_cancel_->setEnabled(false);
  connect(act_cancel_, &QAction::triggered, this, [this] { if (worker_) worker_->request_cancel(); });

  act_fit_ = make_act("Fit View", "F", "Fit 3D camera to model bounding box");
  connect(act_fit_, &QAction::triggered, this, [this] {
    viewport_->fit_view();
    command_dock_->echo_command("fit");
  });
  act_wire_ = make_act("Wireframe", "W", "Toggle wireframe display mode");
  act_wire_->setCheckable(true);
  connect(act_wire_, &QAction::toggled, this, [this](bool on) {
    viewport_->set_wireframe(on);
    command_dock_->echo_command(on ? "wireframe on" : "wireframe off");
  });
  act_xray_ = make_act("X-Ray", "X", "Toggle translucent X-Ray display mode");
  act_xray_->setCheckable(true);
  connect(act_xray_, &QAction::toggled, this, [this](bool on) {
    viewport_->set_xray(on);
    command_dock_->echo_command(on ? "xray on" : "xray off");
  });
  act_theme_ = make_act("Dark Mode", "", "Switch between Light and Dark themes");
  connect(act_theme_, &QAction::triggered, this, &MainWindow::on_toggle_theme);

  // Icon-only main toolbar with modern colorful vector icons + rich hover tooltips
  QToolBar* tb = addToolBar("Main");
  tb->setObjectName("MainToolBar");
  tb->setMovable(false);
  tb->setFloatable(false);
  tb->setToolButtonStyle(Qt::ToolButtonIconOnly);
  tb->setIconSize(QSize(22, 22));

  tb->addAction(act_import_);
  tb->addAction(act_open_proj_);
  tb->addAction(act_save_proj_);
  tb->addSeparator();
  tb->addAction(act_run_);
  tb->addAction(act_verify_);
  tb->addAction(act_export_);
  tb->addSeparator();
  tb->addAction(act_fit_);
  tb->addAction(act_wire_);
  tb->addAction(act_xray_);
  tb->addSeparator();

  pick_group_ = new QButtonGroup(this);
  pick_group_->setExclusive(true);
  auto make_pick_btn = [&](const QString& text, const QString& tip, int id) {
    auto* b = new QToolButton(tb);
    b->setAccessibleName(text);
    b->setToolTip(tip);
    b->setCheckable(true);
    b->setIconSize(QSize(22, 22));
    b->setToolButtonStyle(Qt::ToolButtonIconOnly);
    pick_group_->addButton(b, id);
    tb->addWidget(b);
    return b;
  };
  btn_pick_vol_ = make_pick_btn("Volume", "Pick volumes in 3D (V)", 0);
  btn_pick_surf_ = make_pick_btn("Surface", "Pick surfaces in 3D (S)", 1);
  btn_pick_meas_ = make_pick_btn("Measure", "Measure 3D distance (M)", 2);
  btn_pick_vol_->setChecked(true);
  connect(pick_group_, &QButtonGroup::idClicked, this, [this](int m) {
    viewport_->set_pick_mode(static_cast<PickMode>(m));
    update_status_badges();
  });

  auto* spacer = new QWidget(tb);
  spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  tb->addWidget(spacer);
  tb->addAction(act_theme_);

  // Menus
  QMenu* file_menu = menuBar()->addMenu("&File");
  file_menu->addAction(act_import_);
  file_menu->addAction(act_open_proj_);
  recent_menu_ = file_menu->addMenu("Open &Recent");
  rebuild_recent_menu();
  file_menu->addSeparator();
  file_menu->addAction(act_save_proj_);
  file_menu->addAction(act_save_proj_as_);
  file_menu->addSeparator();
  QMenu* exp_menu = file_menu->addMenu("&Export");
  exp_menu->addAction(act_export_);
  exp_menu->addAction("Save Recipe (.yaml)...", this, &MainWindow::on_save_recipe);
  exp_menu->addAction("Open / Run Recipe (.yaml)...", this, &MainWindow::on_open_recipe);
  exp_menu->addAction("Export Python Script (.py)...", this, &MainWindow::on_export_python);
  file_menu->addSeparator();
  file_menu->addAction("Quit", QKeySequence::Quit, this, &QWidget::close);

  QMenu* edit_menu = menuBar()->addMenu("&Edit");
  edit_menu->addAction(act_undo_);
  edit_menu->addAction(act_redo_);
  edit_menu->addSeparator();
  edit_menu->addAction("Select All Volumes", QKeySequence("Ctrl+A"), this, [this] {
    std::set<std::uint32_t> all;
    for (const auto& v : snapshot_.volumes) all.insert(v.id);
    app_state_.select_volumes(all);
  });
  edit_menu->addAction("Clear Selection", QKeySequence(Qt::Key_Escape), this, [this] {
    app_state_.clear_selection();
    viewport_->clear_measurement();
  });
  edit_menu->addSeparator();
  edit_menu->addAction("Preferences...", QKeySequence("Ctrl+,"), this, &MainWindow::on_preferences);

  QMenu* view_menu = menuBar()->addMenu("&View");
  view_menu->addAction(act_fit_);
  view_menu->addAction(act_wire_);
  view_menu->addAction(act_xray_);
  view_menu->addSeparator();
  view_menu->addAction("Isometric", this, [this] { execute_command("view iso", false); });
  view_menu->addAction("Front (+X)", this, [this] { execute_command("view front", false); });
  view_menu->addAction("Right (+Y)", this, [this] { execute_command("view right", false); });
  view_menu->addAction("Top (+Z)", this, [this] { execute_command("view top", false); });
  view_menu->addSeparator();
  view_menu->addAction("Color by Volume", this, [this] { execute_command("colorby volume", false); });
  view_menu->addAction("Color by Material", this, [this] { execute_command("colorby material", false); });
  view_menu->addAction("Color by Status", this, [this] { execute_command("colorby status", false); });
  view_menu->addAction("Color by BC", this, [this] { execute_command("colorby bc", false); });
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
  pipe_menu->addAction(act_cancel_);

  QMenu* tools_menu = menuBar()->addMenu("&Tools");
  tools_menu->addAction("Auto-Assign Materials from CAD Names", this, [this] {
    if (worker_) return;
    project_.assign_from_cad_names();
    mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
  });
  tools_menu->addAction("Enable Graveyard Shell", this, [this] {
    execute_command(QString("graveyard %1 %2").arg(settings_.gy_margin).arg(settings_.gy_thickness), false);
  });
  tools_menu->addAction("Clear Local Mesh Overrides", this, [this] { execute_command("meshsize clear", false); });
  tools_menu->addAction("Clear Measurement Ruler", this, [this] { viewport_->clear_measurement(); });

  QMenu* win_menu = menuBar()->addMenu("&Window");
  win_menu->addAction("Reset Layout", this, &MainWindow::reset_workspace_layout);

  QMenu* help_menu = menuBar()->addMenu("&Help");
  help_menu->addAction("Command Reference", QKeySequence(Qt::Key_F1), this, [this] {
    if (cmd_dock_) cmd_dock_->show();
    execute_command("help", false);
  });
  help_menu->addAction("Keyboard Shortcuts", this, [this] {
    QMessageBox::information(
        this, "Keyboard Shortcuts",
        "Ctrl+I / Ctrl+O / Ctrl+S : Import / Open Project / Save Project\n"
        "Ctrl+E : Export .h5m | Ctrl+Z / Ctrl+Shift+Z : Undo / Redo\n"
        "F5 / F7 / F12 : Run All / Verify / Toggle Console\n"
        "F / 1 / 3 / 7 / 5 : Fit / Front / Right / Top / Ortho\n"
        "W / X / G : Wireframe / X-Ray / Grid\n"
        "H / Shift+H / I : Hide / Show All / Isolate");
  });
  help_menu->addAction("About cad2dagmc", this, [this] {
    QMessageBox::about(this, "About cad2dagmc",
                       "cad2dagmc 0.1.0<br>CAD to Watertight DAGMC (.h5m) Converter.");
  });
}

void MainWindow::refresh_icons() {
  const QColor col = icon_color_for_theme(theme_);
  setWindowIcon(make_icon(IconId::AppLogo, col, 32));
  act_import_->setIcon(make_icon(IconId::Import, col, 22));
  act_open_proj_->setIcon(make_icon(IconId::Open, col, 22));
  act_save_proj_->setIcon(make_icon(IconId::Save, col, 22));
  act_save_proj_as_->setIcon(make_icon(IconId::Save, col, 22));
  act_run_->setIcon(make_icon(IconId::RunAll, col, 22));
  act_verify_->setIcon(make_icon(IconId::Verify, col, 22));
  act_export_->setIcon(make_icon(IconId::Export, col, 22));
  act_fit_->setIcon(make_icon(IconId::FitView, col, 22));
  act_wire_->setIcon(make_icon(IconId::Wireframe, col, 22));
  act_xray_->setIcon(make_icon(IconId::XRay, col, 22));
  act_theme_->setIcon(make_icon(IconId::ThemeToggle, col, 22));
  act_cancel_->setIcon(make_icon(IconId::Cancel, col, 22));
  if (btn_pick_vol_) btn_pick_vol_->setIcon(make_icon(IconId::PickVolume, col, 22));
  if (btn_pick_surf_) btn_pick_surf_->setIcon(make_icon(IconId::PickSurface, col, 22));
  if (btn_pick_meas_) btn_pick_meas_->setIcon(make_icon(IconId::Measure, col, 22));
  if (cancel_btn_) cancel_btn_->setIcon(make_icon(IconId::Cancel, col, 16));
}

void MainWindow::add_recent_file(const QString& path) {
  if (path.isEmpty()) return;
  QSettings settings("cad2dagmc", "cad2dagmc-gui");
  QStringList list = settings.value("recentFiles").toStringList();
  list.removeAll(path);
  list.prepend(path);
  while (list.size() > 8) list.removeLast();
  settings.setValue("recentFiles", list);
  rebuild_recent_menu();
}

void MainWindow::rebuild_recent_menu() {
  if (!recent_menu_) return;
  recent_menu_->clear();
  QSettings settings("cad2dagmc", "cad2dagmc-gui");
  const QStringList list = settings.value("recentFiles").toStringList();
  if (list.isEmpty()) {
    auto* empty = recent_menu_->addAction("(No recent files)");
    empty->setEnabled(false);
    return;
  }
  for (const QString& p : list) {
    recent_menu_->addAction(p, this, [this, p] { open_cad_file(p); });
  }
}

void MainWindow::reset_workspace_layout() {
  if (tree_dock_) tree_dock_->show();
  if (pipe_dock_) pipe_dock_->show();
  if (cmd_dock_) cmd_dock_->show();
  resizeDocks({tree_dock_, pipe_dock_}, {305, 295}, Qt::Horizontal);
  resizeDocks({cmd_dock_}, {190}, Qt::Vertical);
}

void MainWindow::setup_status_bar() {
  auto* console_btn = new QToolButton(this);
  console_btn->setText("Console (F12)");
  console_btn->setToolTip("Show or hide the bottom Command Line & Diagnostics dock (F12)");
  connect(console_btn, &QToolButton::clicked, this, [this] {
    if (cmd_dock_) cmd_dock_->setVisible(!cmd_dock_->isVisible());
  });
  statusBar()->addWidget(console_btn);

  problems_lbl_ = new QLabel("  0 Errors | 0 Warnings  ", this);
  problems_lbl_->setProperty("role", "muted");
  statusBar()->addWidget(problems_lbl_);

  status_msg_lbl_ = new QLabel(
      "  Ready — drop a CAD/H5M/VTK/STL file, click Import (Ctrl+I), or type 'help' below", this);
  status_msg_lbl_->setProperty("role", "muted");
  statusBar()->addWidget(status_msg_lbl_, 1);

  coords_lbl_ = new QLabel("  XYZ: (—, —, —)  ", this);
  coords_lbl_->setProperty("role", "mono");
  auto* units_lbl = new QLabel("  Units: cm  ", this);
  units_lbl->setProperty("role", "muted");
  sel_lbl_ = new QLabel("  Sel: 0 vols  ", this);
  sel_lbl_->setProperty("role", "accent");
  tris_lbl_ = new QLabel("  0 tris  ", this);
  tris_lbl_->setProperty("role", "mono");
  watertight_badge_ = new Badge("Unverified", "muted", this);

  progress_bar_ = new QProgressBar(this);
  progress_bar_->setRange(0, 100);
  progress_bar_->setFixedWidth(160);
  progress_bar_->setVisible(false);

  cancel_btn_ = new QToolButton(this);
  cancel_btn_->setText("Cancel");
  cancel_btn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  cancel_btn_->setVisible(false);
  connect(cancel_btn_, &QToolButton::clicked, this, [this] {
    if (worker_) {
      worker_->request_cancel();
      show_status_text("Cancelling operation...");
    }
  });

  statusBar()->addPermanentWidget(coords_lbl_);
  statusBar()->addPermanentWidget(units_lbl);
  statusBar()->addPermanentWidget(sel_lbl_);
  statusBar()->addPermanentWidget(tris_lbl_);
  statusBar()->addPermanentWidget(watertight_badge_);
  statusBar()->addPermanentWidget(progress_bar_);
  statusBar()->addPermanentWidget(cancel_btn_);
}

void MainWindow::show_status_text(const QString& msg) {
  if (status_msg_lbl_) status_msg_lbl_->setText("  " + msg);
}

void MainWindow::update_status_badges() {
  if (problems_lbl_) {
    problems_lbl_->setText(QString("  %1 Error(s) | %2 Warning(s)  ").arg(problem_errors_).arg(problem_warnings_));
  }
  if (sel_lbl_) {
    const auto& s = app_state_.selection();
    if (!s.surfaces.empty()) sel_lbl_->setText(QString("  Sel: Surface #%1  ").arg(*s.surfaces.begin()));
    else sel_lbl_->setText(QString("  Sel: %1 vol(s)  ").arg(s.volumes.size()));
  }
  if (tris_lbl_) tris_lbl_->setText(QString("  %1 tris  ").arg(snapshot_.triangle_count));
  if (watertight_badge_) {
    if (watertight_state_ == 1) watertight_badge_->set_status("Watertight: Yes", "pass");
    else if (watertight_state_ == 0) watertight_badge_->set_status("Watertight: No", "error");
    else watertight_badge_->set_status("Unverified", "muted");
  }
}

void MainWindow::mark_dirty(bool dirty) { setWindowModified(dirty); }

namespace {
class LambdaUndoCommand : public QUndoCommand {
 public:
  LambdaUndoCommand(const QString& text, std::function<void()> undo_fn, std::function<void()> redo_fn)
      : QUndoCommand(text), undo_fn_(std::move(undo_fn)), redo_fn_(std::move(redo_fn)) {}
  void undo() override { if (undo_fn_) undo_fn_(); }
  void redo() override {
    if (first_) { first_ = false; return; }
    if (redo_fn_) redo_fn_();
  }
 private:
  std::function<void()> undo_fn_;
  std::function<void()> redo_fn_;
  bool first_ = true;
};
}  // namespace

void MainWindow::push_metadata_undo(const QString& text,
                                    std::function<void()> undo_fn,
                                    std::function<void()> redo_fn) {
  undo_stack_.push(new LambdaUndoCommand(text, std::move(undo_fn), std::move(redo_fn)));
}

void MainWindow::apply_theme(ThemeMode mode) {
  theme_ = mode;
  apply_application_theme(mode);
  viewport_->set_dark_theme(mode == ThemeMode::Dark);
  act_theme_->setText(mode == ThemeMode::Dark ? "Light Mode" : "Dark Mode");
  refresh_icons();
  if (materials_panel_) materials_panel_->refresh(snapshot_.volumes);
}

void MainWindow::on_heal() { execute_command("heal " + QString::number(settings_.heal_tol, 'g', 8), false); }
void MainWindow::on_imprint() {
  execute_command("imprint " + QString::number(settings_.imprint_fuzzy, 'g', 8) + " " +
                      QString::fromStdString(settings_.overlaps), false);
}
void MainWindow::on_facet() {
  if (settings_.graveyard) {
    execute_command(QString("graveyard %1 %2").arg(settings_.gy_margin).arg(settings_.gy_thickness), false);
  }
  execute_command(QString("facet %1 %2 %3 %4").arg(settings_.deflection, 0, 'g', 6)
                      .arg(settings_.angular_deg, 0, 'g', 4)
                      .arg(settings_.min_size, 0, 'g', 6)
                      .arg(settings_.max_size, 0, 'g', 6), false);
}
void MainWindow::on_verify() { execute_command("verify " + QString::number(settings_.ray_samples), false); }
void MainWindow::on_verify_openmc() {
  const int parts = openmc_particles_ ? openmc_particles_->value() : 10000;
  execute_command("verify_openmc " + QString::number(parts), false);
}
void MainWindow::run_openmc_verify_cmd(std::size_t particles,
                                       std::size_t vol_samples,
                                       const QString& python_hint,
                                       const QString& raw_cmd,
                                       bool from_console) {
  auto timer = std::make_shared<QElapsedTimer>();
  timer->start();
  auto holder = std::make_shared<api::OpenmcVerifySummary>();
  const std::string py_s = python_hint.toStdString();
  run_async_task(
      "Running OpenMC neutronics validation...",
      [this, particles, vol_samples, py_s, holder](ProgressSink sink, CancelToken cancel) -> Status {
        auto res = project_.verify_openmc(particles, vol_samples, py_s, sink, cancel);
        if (res.is_err()) return Status::err(res.error().code, res.error().message);
        *holder = std::move(res.value());
        return Status::ok();
      },
      [this, raw_cmd, from_console, holder, timer](bool ok, const QString& err) {
        const double secs = static_cast<double>(timer->elapsed()) / 1000.0;
        if (!ok) {
          command_dock_->log_error(QString("OpenMC validation failed (%1 s): %2").arg(secs, 0, 'f', 2).arg(err));
          if (!from_console) command_dock_->echo_command(raw_cmd, false);
          return;
        }
        command_dock_->log_info(QString::fromStdString(holder->text_report));
        if (!holder->issues.empty()) {
          api::VerifySummary vs;
          vs.passed = holder->passed;
          vs.watertight = holder->lost_particles == 0;
          vs.total_volumes = snapshot_.volumes.size();
          vs.total_surfaces = snapshot_.surfaces.size();
          vs.total_triangles = snapshot_.triangle_count;
          vs.total_ray_leaks = holder->lost_particles;
          vs.text_report = holder->text_report;
          vs.issues = holder->issues;
          command_dock_->set_verify_summary(vs, snapshot_.volumes);
        }
        refresh_viewport(false);
        if (cmd_dock_) cmd_dock_->show();
        if (toast_) {
          toast_->show_message(holder->passed
                                   ? QString("OpenMC validation passed (%1 particles, 0 lost)")
                                         .arg(holder->particles_simulated)
                                   : QString("OpenMC validation failed (%1 lost particles)")
                                         .arg(holder->lost_particles),
                               !holder->passed);
        }
        if (!from_console) command_dock_->echo_command(raw_cmd, true);
      },
      true, false);
}
void MainWindow::on_run_all() {
  if (!snapshot_.has_geometry && !snapshot_.has_facets) on_import();
  else execute_command("run_all", false);
}
void MainWindow::on_toggle_theme() {
  execute_command(theme_ == ThemeMode::Light ? "theme dark" : "theme light", false);
}

}  // namespace cad2dagmc::gui
