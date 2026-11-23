// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/main_window.hpp"

#include <QElapsedTimer>
#include <QFileDialog>
#include <QMenu>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QToolBar>

#include "meshx/gui/command_exec.hpp"
#include "meshx/gui/icons.hpp"

namespace meshx::gui {

void MainWindow::set_workbench(WorkbenchMode mode) {
  app_state_.set_workbench(mode);
}

void MainWindow::setup_workbench_toolbar(QToolBar* tb, QMenu* view_menu) {
  workbench_seg_ = new SegmentedControl({"DAGMC", "FEM"}, tb);
  workbench_seg_->setAccessibleName("WorkbenchSwitcher");
  workbench_seg_->setToolTip("Switch between DAGMC (.h5m) and FEM (.exo) workbenches (Ctrl+1 / Ctrl+2)");
  QAction* act_wb_w = tb->insertWidget(act_run_, workbench_seg_);
  tb->insertSeparator(act_run_);
  (void)act_wb_w;

  connect(workbench_seg_, &SegmentedControl::current_index_changed, this, [this](int idx) {
    set_workbench(idx == 1 ? WorkbenchMode::Fem : WorkbenchMode::Dagmc);
  });

  auto make_act = [this](const QString& text, const QString& tip) {
    auto* a = new QAction(text, this);
    a->setToolTip(tip);
    return a;
  };
  act_fem_mesh_ = make_act("Mesh 3D", "Generate conformal FEM 3D tetrahedral mesh (Gmsh)");
  act_fem_refine_ = make_act("Auto-Refine", "Iteratively refine poor FEM tetrahedra");
  act_fem_verify_ = make_act("Check Quality", "Audit FEM scaled Jacobian, dihedral & conformity");
  act_fem_export_ = make_act("Export .exo", "Export native Exodus II (.exo) mesh");
  connect(act_fem_mesh_, &QAction::triggered, this, &MainWindow::on_fem_mesh);
  connect(act_fem_refine_, &QAction::triggered, this, &MainWindow::on_fem_auto_refine);
  connect(act_fem_verify_, &QAction::triggered, this, &MainWindow::on_fem_verify);
  connect(act_fem_export_, &QAction::triggered, this, &MainWindow::on_export_exodus);

  tb->insertAction(act_fit_, act_fem_mesh_);
  tb->insertAction(act_fit_, act_fem_refine_);
  tb->insertAction(act_fit_, act_fem_verify_);
  tb->insertAction(act_fit_, act_fem_export_);

  // Extend Color-By dropdown with FEM Block & FEM Scaled Jacobian modes (Step F5.5)
  if (btn_color_by_ && btn_color_by_->menu() && color_by_group_) {
    QMenu* cm = btn_color_by_->menu();
    cm->addSeparator();
    const std::pair<const char*, ColorByMode> fem_modes[] = {
        {"Color: Element Block", ColorByMode::ElementBlock},
        {"Color: FEM Quality (SJ)", ColorByMode::FemQuality},
    };
    for (const auto& [lbl, md] : fem_modes) {
      QAction* a = cm->addAction(lbl);
      a->setCheckable(true);
      a->setData(static_cast<int>(md));
      color_by_group_->addAction(a);
      connect(a, &QAction::triggered, this, [this, mode = md] {
        viewport_->set_color_by(mode);
      });
    }
  }

  if (view_menu) {
    QMenu* wb_menu = view_menu->addMenu("Workbench");
    auto* wb_grp = new QActionGroup(wb_menu);
    wb_grp->setExclusive(true);
    act_wb_dagmc_ = wb_menu->addAction("DAGMC Neutronics (Ctrl+1)", QKeySequence("Ctrl+1"),
                                       this, [this] { set_workbench(WorkbenchMode::Dagmc); });
    act_wb_fem_ = wb_menu->addAction("FEM Thermomechanics (Ctrl+2)", QKeySequence("Ctrl+2"),
                                     this, [this] { set_workbench(WorkbenchMode::Fem); });
    act_wb_dagmc_->setCheckable(true);
    act_wb_fem_->setCheckable(true);
    wb_grp->addAction(act_wb_dagmc_);
    wb_grp->addAction(act_wb_fem_);
  }
}

void MainWindow::setup_fem_docks(QScrollArea* dagmc_pipe_scroll) {
  explorer_stack_ = new QStackedWidget(tree_dock_);
  explorer_stack_->addWidget(explorer_tabs_);
  fem_explorer_ = new FemExplorerPanel(explorer_stack_);
  explorer_stack_->addWidget(fem_explorer_);
  tree_dock_->setWidget(explorer_stack_);

  pipeline_stack_ = new QStackedWidget(pipe_dock_);
  pipeline_stack_->addWidget(dagmc_pipe_scroll);
  fem_pipeline_ = new FemPipelinePanel(pipeline_stack_);
  pipeline_stack_->addWidget(fem_pipeline_);

  auto* right_split = new QSplitter(Qt::Vertical, pipe_dock_);
  right_split->addWidget(pipeline_stack_);
  right_split->addWidget(props_panel_);
  right_split->setStretchFactor(0, 3);
  right_split->setStretchFactor(1, 2);
  pipe_dock_->setWidget(right_split);

  // Wire FEM Explorer signals
  connect(fem_explorer_, &FemExplorerPanel::volumes_selected, &app_state_, &AppState::select_volumes);
  connect(fem_explorer_, &FemExplorerPanel::volume_visibility_toggled, this,
          [this](std::uint32_t vid, bool vis) {
            auto hidden = app_state_.selection().hidden;
            if (vis) hidden.erase(vid); else hidden.insert(vid);
            app_state_.set_hidden(hidden);
          });
  connect(fem_explorer_, &FemExplorerPanel::block_assign_requested, this,
          [this](std::uint32_t bid, const QString& bname) {
            if (worker_) return;
            const auto& sel = app_state_.selection().volumes;
            if (sel.empty()) { command_dock_->log_error("Select one or more volumes first."); return; }
            std::vector<std::uint32_t> ids(sel.begin(), sel.end());
            project_.set_volume_block(ids, bid, bname.toStdString());
            mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
          });
  connect(fem_explorer_, &FemExplorerPanel::sideset_from_surfaces_requested, this,
          [this](const QString& name, const QString& bc_type) {
            if (worker_) return;
            const auto& surfs = app_state_.selection().surfaces;
            if (surfs.empty()) { command_dock_->log_error("Select one or more surfaces first."); return; }
            std::vector<std::uint32_t> ids(surfs.begin(), surfs.end());
            project_.create_sideset(ids, 0, name.toStdString(), bc_type.toStdString());
            mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
          });
  connect(fem_explorer_, &FemExplorerPanel::sideset_from_plane_requested, this,
          [this](int axis, double off, const QString& name, const QString& bc_type) {
            if (worker_) return;
            const Vec3 pt = (axis == 0) ? Vec3{off, 0, 0} : ((axis == 1) ? Vec3{0, off, 0} : Vec3{0, 0, off});
            const Vec3 nm = (axis == 0) ? Vec3{1, 0, 0} : ((axis == 1) ? Vec3{0, 1, 0} : Vec3{0, 0, 1});
            const std::uint32_t sid = project_.create_sideset_by_plane(pt, nm, 0, name.toStdString(), bc_type.toStdString());
            if (sid == 0) command_dock_->log_error("No surfaces found on that plane.");
            else { mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors(); }
          });
  connect(fem_explorer_, &FemExplorerPanel::nodeset_from_surfaces_requested, this,
          [this](const QString& name) {
            if (worker_) return;
            const auto& surfs = app_state_.selection().surfaces;
            if (surfs.empty()) { command_dock_->log_error("Select a surface first."); return; }
            std::vector<std::uint32_t> ids(surfs.begin(), surfs.end());
            project_.create_nodeset_by_surfaces(ids, 0, name.toStdString());
            mark_dirty(); refresh_snapshot(); refresh_volume_tree();
          });
  connect(fem_explorer_, &FemExplorerPanel::clear_fem_sets_requested, this, [this] {
    if (worker_) return;
    project_.clear_fem_sets();
    mark_dirty(); refresh_snapshot(); refresh_volume_tree();
  });
  connect(fem_explorer_, &FemExplorerPanel::sizing_field_requested, this,
          [this](const QString& kind, std::uint32_t id, double mn, double mx) {
            if (worker_) return;
            if (kind == "Volume") project_.set_volume_mesh_size(id, mn, mx);
            else if (kind == "Surface") project_.set_surface_mesh_size(id, mn, mx);
            else project_.set_curve_mesh_size(id, mn, mx);
            mark_dirty(); refresh_snapshot(); refresh_volume_tree();
          });
  connect(fem_explorer_, &FemExplorerPanel::clear_sizing_fields_requested, this, [this] {
    if (worker_) return;
    project_.clear_mesh_size_overrides();
    mark_dirty(); refresh_snapshot(); refresh_volume_tree();
  });

  // Wire FEM Pipeline signals
  connect(fem_pipeline_, &FemPipelinePanel::import_requested, this, &MainWindow::on_import);
  connect(fem_pipeline_, &FemPipelinePanel::heal_requested, this, [this](double tol) {
    settings_.heal_tol = tol;
    on_heal();
  });
  connect(fem_pipeline_, &FemPipelinePanel::imprint_requested, this,
          [this](const QString& ov, const QString&) {
            settings_.overlaps = ov.toStdString();
            on_imprint();
          });
  connect(fem_pipeline_, &FemPipelinePanel::sync_sets_requested, this, [this] {
    if (worker_) return;
    refresh_snapshot();
    refresh_volume_tree();
    command_dock_->log_info("Synchronized FEM blocks, sidesets, and nodesets.");
  });
  connect(fem_pipeline_, &FemPipelinePanel::mesh_requested, this, &MainWindow::on_fem_mesh);
  connect(fem_pipeline_, &FemPipelinePanel::auto_refine_requested, this, &MainWindow::on_fem_auto_refine);
  connect(fem_pipeline_, &FemPipelinePanel::verify_requested, this, &MainWindow::on_fem_verify);
  connect(fem_pipeline_, &FemPipelinePanel::export_exodus_requested, this, &MainWindow::on_export_exodus);
  connect(fem_pipeline_, &FemPipelinePanel::export_vtu_requested, this, &MainWindow::on_export_vtu);
  connect(fem_pipeline_, &FemPipelinePanel::export_msh_requested, this, &MainWindow::on_export_msh);
  connect(fem_pipeline_, &FemPipelinePanel::zoom_worst_requested, this,
          [this](Vec3 pt) { viewport_->focus_point(pt); });

  connect(&app_state_, &AppState::workbench_changed, this, &MainWindow::sync_workbench_ui);
}

void MainWindow::sync_workbench_ui(WorkbenchMode mode) {
  const bool is_fem = (mode == WorkbenchMode::Fem);
  if (workbench_seg_) workbench_seg_->set_current_index(is_fem ? 1 : 0);
  if (explorer_stack_) explorer_stack_->setCurrentIndex(is_fem ? 1 : 0);
  if (pipeline_stack_) pipeline_stack_->setCurrentIndex(is_fem ? 1 : 0);
  if (act_run_) act_run_->setVisible(!is_fem);
  if (act_verify_) act_verify_->setVisible(!is_fem);
  if (act_export_) act_export_->setVisible(!is_fem);
  if (act_fem_mesh_) act_fem_mesh_->setVisible(is_fem);
  if (act_fem_refine_) act_fem_refine_->setVisible(is_fem);
  if (act_fem_verify_) act_fem_verify_->setVisible(is_fem);
  if (act_fem_export_) act_fem_export_->setVisible(is_fem);
  if (act_wb_dagmc_) { act_wb_dagmc_->blockSignals(true); act_wb_dagmc_->setChecked(!is_fem); act_wb_dagmc_->blockSignals(false); }
  if (act_wb_fem_) { act_wb_fem_->blockSignals(true); act_wb_fem_->setChecked(is_fem); act_wb_fem_->blockSignals(false); }

  const QColor col = icon_color_for_theme(theme_);
  if (act_fem_mesh_) act_fem_mesh_->setIcon(make_icon(IconId::RunAll, col, 22));
  if (act_fem_refine_) act_fem_refine_->setIcon(make_icon(IconId::Heal, col, 22));
  if (act_fem_verify_) act_fem_verify_->setIcon(make_icon(IconId::Verify, col, 22));
  if (act_fem_export_) act_fem_export_->setIcon(make_icon(IconId::Export, col, 22));

  refresh_fem_views();
}

void MainWindow::refresh_fem_views() {
  if (fem_explorer_) fem_explorer_->refresh(snapshot_, app_state_.selection().hidden);
}

void MainWindow::on_fem_mesh() {
  if (!project_.has_geometry()) { command_dock_->log_error("Import CAD geometry first."); return; }
  const api::FemMeshSpec spec = fem_pipeline_ ? fem_pipeline_->current_mesh_spec() : api::FemMeshSpec{};
  run_async_task("Meshing 3D FEM...", [this, spec](ProgressSink p, CancelToken c) {
    return project_.generate_fem_mesh(spec, std::move(p), std::move(c));
  }, [this](bool ok, const QString& err) {
    if (!ok) { command_dock_->log_error("FEM mesh failed: " + err); return; }
    mark_dirty();
    refresh_snapshot();
    refresh_volume_tree();
    refresh_viewport(true);
    command_dock_->log_info(QString("Generated FEM 3D mesh (%1 tetrahedra).").arg(snapshot_.tet_count));
    on_fem_verify();
  }, true, true);
}

void MainWindow::on_fem_auto_refine() {
  if (!project_.has_geometry()) { command_dock_->log_error("Import CAD geometry first."); return; }
  const api::FemAutoRefineSpec spec =
      fem_pipeline_ ? fem_pipeline_->current_refine_spec() : api::FemAutoRefineSpec{};
  run_async_task("Auto-refining FEM mesh...", [this, spec](ProgressSink p, CancelToken c) {
    return project_.auto_refine_fem(spec, std::move(p), std::move(c));
  }, [this](bool ok, const QString& err) {
    if (!ok) { command_dock_->log_error("FEM auto-refine failed: " + err); return; }
    mark_dirty();
    refresh_snapshot();
    refresh_volume_tree();
    refresh_viewport(true);
    command_dock_->log_info(QString("FEM auto-refine completed (%1 tets).").arg(snapshot_.tet_count));
    on_fem_verify();
  }, true, true);
}

void MainWindow::on_fem_verify() {
  if (!project_.has_facets()) { command_dock_->log_error("Generate or import a mesh first."); return; }
  const double min_sj = fem_pipeline_ ? fem_pipeline_->current_refine_spec().min_scaled_jacobian : 0.10;
  auto res = project_.verify_fem(min_sj);
  if (res.is_err()) {
    command_dock_->log_error("FEM audit failed: " + QString::fromStdString(res.error().message));
    return;
  }
  const api::FemQualitySummary& q = res.value();
  snapshot_.fem_blocks.clear();
  for (const auto& b : q.blocks) snapshot_.fem_blocks[b.vol_id] = b;

  bool has_worst = false;
  Vec3 worst_pt{};
  const api::MeshBuffer mbuf = project_.mesh_buffer();
  for (const auto& mk : mbuf.issue_markers) {
    if (mk.kind == 3) {
      has_worst = true;
      worst_pt = mk.position;
      break;
    }
  }
  if (fem_pipeline_) fem_pipeline_->set_quality_summary(q, has_worst, worst_pt);
  refresh_fem_views();
  refresh_viewport(false);
  api::VerifySummary vs;
  vs.passed = q.passed;
  vs.watertight = q.conformal_boundary;
  vs.total_volumes = q.total_blocks;
  vs.total_triangles = q.total_tets;
  vs.text_report = q.text_report;
  vs.issues = q.issues;
  command_dock_->set_verify_summary(vs, snapshot_.volumes);
  command_dock_->log_info(QString("FEM Audit: %1 | min SJ=%2 | inverted=%3")
                              .arg(q.passed ? "PASSED" : "FAILED")
                              .arg(q.min_scaled_jacobian, 0, 'f', 3)
                              .arg(q.inverted_tets));
}

void MainWindow::on_export_exodus() {
  if (!project_.has_facets()) { command_dock_->log_error("Generate or import a FEM mesh first."); return; }
  const QString path = QFileDialog::getSaveFileName(
      this, "Export Exodus II (.exo)", "model.exo", "Exodus II (*.exo *.e);;All Files (*)");
  if (path.isEmpty()) return;
  const Status st = project_.export_fem(path.toStdString());
  if (st.is_err()) {
    command_dock_->log_error("Exodus export failed: " + QString::fromStdString(st.error().message));
    return;
  }
  command_dock_->log_info("Exported Exodus II: " + path);
}

void MainWindow::on_export_vtu() {
  if (!project_.has_facets()) { command_dock_->log_error("Generate or import a FEM mesh first."); return; }
  const QString path = QFileDialog::getSaveFileName(
      this, "Export ParaView VTU (.vtu)", "model.vtu", "VTK UnstructuredGrid (*.vtu);;All Files (*)");
  if (path.isEmpty()) return;
  const Status st = project_.export_fem("", "", path.toStdString());
  if (st.is_err()) {
    command_dock_->log_error("VTU export failed: " + QString::fromStdString(st.error().message));
    return;
  }
  command_dock_->log_info("Exported VTU: " + path);
}

void MainWindow::on_export_msh() {
  if (!project_.has_facets()) { command_dock_->log_error("Generate or import a FEM mesh first."); return; }
  const QString path = QFileDialog::getSaveFileName(
      this, "Export Gmsh (.msh)", "model.msh", "Gmsh MSH v4 (*.msh);;All Files (*)");
  if (path.isEmpty()) return;
  const Status st = project_.export_fem("", path.toStdString());
  if (st.is_err()) {
    command_dock_->log_error("MSH export failed: " + QString::fromStdString(st.error().message));
    return;
  }
  command_dock_->log_info("Exported Gmsh MSH: " + path);
}

}  // namespace meshx::gui
