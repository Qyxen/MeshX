// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/main_window.hpp"

#include <QButtonGroup>
#include <QComboBox>
#include <QDockWidget>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QMenu>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "cad2dagmc/gui/command_exec.hpp"
#include "cad2dagmc/gui/icons.hpp"

namespace cad2dagmc::gui {

void MainWindow::setup_docks() {
  // Left Dock: Coreform Cubit-style Model Tree + Properties (Split Vertically)
  tree_dock_ = new QDockWidget("Model Tree", this);
  tree_dock_->setObjectName("ModelTreeDock");
  tree_dock_->setMinimumWidth(260);
  tree_dock_->setTitleBarWidget(new DockTitleBar("Model Tree", tree_dock_));

  auto* left_split = new QSplitter(Qt::Vertical, tree_dock_);
  explorer_tabs_ = new QTabWidget(left_split);
  auto* tree_panel = new QWidget(explorer_tabs_);
  auto* tree_lay = new QVBoxLayout(tree_panel);
  tree_lay->setContentsMargins(6, 6, 6, 6);
  tree_lay->setSpacing(5);

  // Cubit-style "Current View: [Full Tree | Volumes & Surfaces]" selector
  auto* view_row = new QHBoxLayout();
  view_row->setContentsMargins(0, 0, 0, 0);
  view_row->addWidget(new QLabel("Current View:", tree_panel));
  auto* view_combo = new QComboBox(tree_panel);
  view_combo->addItems({"Full Tree", "Volumes & Surfaces", "Unassigned Only", "Issues Only", "Hidden Only"});
  view_row->addWidget(view_combo, 1);

  tree_filter_ = new QLineEdit(tree_panel);
  tree_filter_->setPlaceholderText("Filter entities (Ctrl+F)...");

  // Category overview tree (Cubit-style: Volumes, Surfaces, Materials, Boundary Conditions, Graveyard)
  category_tree_ = new QTreeWidget(tree_panel);
  category_tree_->setHeaderLabels({"Name", "Id"});
  category_tree_->setAlternatingRowColors(true);
  category_tree_->setMaximumHeight(138);
  category_tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  category_tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);

  tree_model_ = new ProjectTreeModel(this);
  tree_proxy_ = new ProjectTreeFilterProxy(this);
  tree_proxy_->setSourceModel(tree_model_);

  connect(tree_filter_, &QLineEdit::textChanged, tree_proxy_, &ProjectTreeFilterProxy::set_search_text);
  connect(view_combo, &QComboBox::currentIndexChanged, this, [this](int idx) {
    category_tree_->setVisible(idx == 0);
    tree_proxy_->set_pill_mode(idx <= 1 ? 0 : (idx - 1));
  });
  connect(category_tree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, int) {
    if (!item || !item->parent()) return;
    const int kind = item->data(0, Qt::UserRole).toInt();
    const std::uint32_t id = item->data(0, Qt::UserRole + 1).toUInt();
    if (kind == 0 && id != 0) app_state_.select_volumes({id});
    else if (kind == 1 && id != 0) app_state_.select_surface(id);
  });

  volume_tree_ = new QTreeView(tree_panel);
  volume_tree_->setModel(tree_proxy_);
  volume_tree_->setAlternatingRowColors(true);
  volume_tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  volume_tree_->setSelectionBehavior(QAbstractItemView::SelectRows);
  volume_tree_->setItemDelegateForColumn(2, new MaterialComboDelegate(tree_model_, volume_tree_));
  volume_tree_->setContextMenuPolicy(Qt::CustomContextMenu);
  auto* hdr = volume_tree_->header();
  hdr->setStretchLastSection(false);
  hdr->setSectionResizeMode(0, QHeaderView::Fixed);
  hdr->setSectionResizeMode(1, QHeaderView::Stretch);
  hdr->setSectionResizeMode(2, QHeaderView::Interactive);
  hdr->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  volume_tree_->setColumnWidth(0, 52);
  volume_tree_->setColumnWidth(2, 88);

  connect(volume_tree_->selectionModel(), &QItemSelectionModel::selectionChanged,
          this, [this](const QItemSelection&, const QItemSelection&) {
            const auto rows = volume_tree_->selectionModel()->selectedRows(0);
            if (rows.size() == 1 &&
                rows.first().data(KindRole).toInt() == static_cast<int>(TreeItemKind::Surface)) {
              app_state_.select_surface(rows.first().data(EntityIdRole).toUInt());
              return;
            }
            std::set<std::uint32_t> sel;
            for (const QModelIndex& idx : rows) {
              if (idx.data(KindRole).toInt() == static_cast<int>(TreeItemKind::Volume)) {
                sel.insert(idx.data(EntityIdRole).toUInt());
              }
            }
            app_state_.select_volumes(sel);
          });
  connect(tree_model_, &ProjectTreeModel::volume_visibility_toggled, this,
          [this](std::uint32_t vid, bool vis) {
            auto hidden = app_state_.selection().hidden;
            if (vis) hidden.erase(vid); else hidden.insert(vid);
            app_state_.set_hidden(hidden);
          });
  connect(tree_model_, &ProjectTreeModel::volume_material_edited, this,
          [this](std::uint32_t vid, const QString& mat) {
            execute_command(QString("material id %1 %2").arg(vid).arg(quote_command_arg(mat)), false);
          });
  connect(tree_model_, &ProjectTreeModel::surface_bc_edited, this,
          [this](std::uint32_t sid, const QString& bc) {
            if (worker_) return;
            project_.set_surface_bc({sid}, bc.toStdString());
            on_settings_changed(pipeline_state_, StepId::Materials);
            mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
          });
  connect(volume_tree_, &QTreeView::customContextMenuRequested, this, [this](const QPoint& pos) {
    QMenu menu(this);
    menu.addAction("Fit View (F)", this, [this] { execute_command("fit", false); });
    menu.addAction("Isolate Selected (I)", this, [this] { execute_command("isolate", false); });
    menu.addAction("Hide Selected (H)", this, [this] { execute_command("hide", false); });
    menu.addAction("Show All (Shift+H)", this, [this] { execute_command("show all", false); });
    menu.exec(volume_tree_->viewport()->mapToGlobal(pos));
  });

  tree_lay->addLayout(view_row);
  tree_lay->addWidget(tree_filter_);
  tree_lay->addWidget(category_tree_);
  tree_lay->addWidget(volume_tree_, 1);
  explorer_tabs_->addTab(tree_panel, "Hierarchy");

  materials_panel_ = new MaterialsPanel(explorer_tabs_);
  connect(materials_panel_, &MaterialsPanel::material_selected_volumes_requested, this,
          [this](const QString& mat) {
            if (worker_) return;
            const auto& sel = app_state_.selection().volumes;
            if (sel.empty()) { command_dock_->log_error("Select one or more volumes first."); return; }
            std::vector<std::uint32_t> ids(sel.begin(), sel.end());
            project_.assign_material(ids, mat.toStdString(), true);
            on_settings_changed(pipeline_state_, StepId::Materials);
            mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
            update_properties_panel(sel);
            command_dock_->echo_command("material selected " + quote_command_arg(mat));
          });
  connect(materials_panel_, &MaterialsPanel::material_glob_requested, this,
          [this](const QString& glob, const QString& mat) {
            execute_command("material " + quote_command_arg(glob) + " " + quote_command_arg(mat), false);
          });
  connect(materials_panel_, &MaterialsPanel::auto_assign_cad_names_requested, this, [this] {
    if (worker_) return;
    const std::size_t n = project_.assign_from_cad_names();
    on_settings_changed(pipeline_state_, StepId::Materials);
    mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
    command_dock_->log_info(QString("Auto-assigned materials from CAD names to %1 volume(s).").arg(n));
  });
  connect(materials_panel_, &MaterialsPanel::auto_assign_rules_applied, this,
          [this](const std::map<std::uint32_t, std::string>& assignments) {
            if (worker_) return;
            for (const auto& [vid, mat] : assignments) project_.assign_material({vid}, mat, true);
            on_settings_changed(pipeline_state_, StepId::Materials);
            mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
            command_dock_->log_info(QString("Applied Auto-Assign Rules to %1 volume(s).").arg(assignments.size()));
          });
  connect(materials_panel_, &MaterialsPanel::material_color_changed, this,
          [this](const QString&, const QColor&) {
            tree_model_->set_material_colors(materials_panel_->material_colors());
          });
  connect(materials_panel_, &MaterialsPanel::select_volumes_requested, &app_state_, &AppState::select_volumes);
  connect(materials_panel_, &MaterialsPanel::assign_plane_bc_requested, this,
          [this](int axis, double offset, const QString& kind, double tol) {
            if (worker_) return;
            const Vec3 pt = (axis == 0) ? Vec3{offset, 0, 0} : ((axis == 1) ? Vec3{0, offset, 0} : Vec3{0, 0, offset});
            const Vec3 nm = (axis == 0) ? Vec3{1, 0, 0} : ((axis == 1) ? Vec3{0, 1, 0} : Vec3{0, 0, 1});
            const std::size_t n = project_.assign_bc_by_plane(pt, nm, kind.toStdString(), tol);
            on_settings_changed(pipeline_state_, StepId::Materials);
            mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
            command_dock_->log_info(QString("Assigned '%1' BC to %2 surface(s).").arg(kind).arg(n));
            command_dock_->echo_command(QString("bc plane %1 %2 %3 %4 %5 %6 %7").arg(pt.x).arg(pt.y).arg(pt.z).arg(nm.x).arg(nm.y).arg(nm.z).arg(kind));
          });
  connect(materials_panel_, &MaterialsPanel::pick_planar_face_requested, this,
          [this](int, const QString& kind, double) {
            const auto& surfs = app_state_.selection().surfaces;
            if (surfs.empty()) { command_dock_->log_error("Select a surface in the 3D viewport or Model Tree first."); return; }
            const std::uint32_t sid = *surfs.begin();
            project_.set_surface_bc({sid}, kind.toStdString());
            on_settings_changed(pipeline_state_, StepId::Materials);
            mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
            update_surface_properties(sid);
          });
  explorer_tabs_->addTab(materials_panel_, "Materials && BCs");

  props_panel_ = new PropertiesPanel(left_split);
  connect(props_panel_, &PropertiesPanel::volume_rename_requested, this, [this](std::uint32_t vid, const QString& new_name) {
    if (worker_) return;
    if (project_.rename_volume(vid, new_name.toStdString())) {
      mark_dirty(); refresh_snapshot(); refresh_volume_tree(); update_properties_panel(app_state_.selection().volumes);
    }
  });
  connect(props_panel_, &PropertiesPanel::material_assign_requested, this, [this](const std::vector<std::uint32_t>& ids, const QString& mat) {
    if (worker_) return;
    project_.assign_material(ids, mat.toStdString(), true);
    on_settings_changed(pipeline_state_, StepId::Materials);
    mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
    update_properties_panel(std::set<std::uint32_t>(ids.begin(), ids.end()));
    command_dock_->echo_command("material selected " + quote_command_arg(mat));
  });
  connect(props_panel_, &PropertiesPanel::surface_bc_assign_requested, this, [this](std::uint32_t sid, const QString& bc) {
    if (worker_) return;
    project_.set_surface_bc({sid}, bc.toStdString());
    on_settings_changed(pipeline_state_, StepId::Materials);
    mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors(); update_surface_properties(sid);
  });
  connect(props_panel_, &PropertiesPanel::jump_to_volume_requested, this, [this](std::uint32_t vid) { app_state_.select_volumes({vid}); });
  connect(props_panel_, &PropertiesPanel::local_mesh_size_requested, this, [this](const std::vector<std::uint32_t>& ids, double mn, double mx) {
    if (worker_) return;
    for (std::uint32_t vid : ids) {
      project_.set_volume_mesh_size(vid, mn, mx);
      command_dock_->echo_command(QString("meshsize vol %1 %2 %3").arg(vid).arg(mn).arg(mx));
    }
    on_settings_changed(pipeline_state_, StepId::Facet); mark_dirty(); refresh_snapshot();
  });
  connect(props_panel_, &PropertiesPanel::surface_mesh_size_requested, this, [this](std::uint32_t sid, double mn, double mx) {
    execute_command(QString("meshsize surf %1 %2 %3").arg(sid).arg(mn).arg(mx), false);
  });

  left_split->addWidget(explorer_tabs_);
  left_split->addWidget(props_panel_);
  left_split->setStretchFactor(0, 3);
  left_split->setStretchFactor(1, 2);
  tree_dock_->setWidget(left_split);
  addDockWidget(Qt::LeftDockWidgetArea, tree_dock_);

  // Right Dock: Coreform Cubit-style Command Panel with Top Mode Icon Bar
  pipe_dock_ = new QDockWidget("Command Panel", this);
  pipe_dock_->setObjectName("PipelineDock");
  pipe_dock_->setMinimumWidth(285);
  pipe_dock_->setTitleBarWidget(new DockTitleBar("Command Panel", pipe_dock_));

  auto* cmd_panel = new QWidget(pipe_dock_);
  auto* cmd_lay = new QVBoxLayout(cmd_panel);
  cmd_lay->setContentsMargins(8, 8, 8, 8);
  cmd_lay->setSpacing(8);

  // Cubit-style "Mode" icon strip at top of Command Panel
  auto* mode_box = new QGroupBox("Mode", cmd_panel);
  auto* mode_row = new QHBoxLayout(mode_box);
  mode_row->setContentsMargins(6, 6, 6, 6);
  mode_row->setSpacing(4);
  mode_group_ = new QButtonGroup(this);
  mode_group_->setExclusive(true);
  const char* kModeTips[6] = {
      "1. Import CAD / Mesh Geometry",
      "2. Heal B-Rep Geometry",
      "3. Imprint & Merge Shared Surfaces",
      "4. Materials, Boundary Conditions & Graveyard",
      "5. Faceting & Local Mesh Sizing",
      "6. Verify Watertightness & Export .h5m"};
  for (int i = 0; i < 6; ++i) {
    auto* b = new QToolButton(mode_box);
    b->setCheckable(true);
    b->setChecked(i == 0);
    b->setFixedSize(36, 36);
    b->setIconSize(QSize(24, 24));
    b->setToolTip(kModeTips[i]);
    b->setAccessibleName(kModeTips[i]);
    mode_group_->addButton(b, i);
    mode_row->addWidget(b);
  }
  cmd_lay->addWidget(mode_box);

  // Active mode header (Title + Status Badge + Summary)
  auto* hdr_frame = new QFrame(cmd_panel);
  auto* hdr_v = new QVBoxLayout(hdr_frame);
  hdr_v->setContentsMargins(4, 2, 4, 2);
  hdr_v->setSpacing(2);
  auto* hdr_top = new QHBoxLayout();
  cmd_mode_title_ = new QLabel("1. Import Geometry", hdr_frame);
  cmd_mode_title_->setStyleSheet("font-weight: 700; font-size: 10.5pt;");
  cmd_mode_badge_ = new Badge("Ready", "info", hdr_frame);
  hdr_top->addWidget(cmd_mode_title_, 1);
  hdr_top->addWidget(cmd_mode_badge_);
  cmd_mode_summary_ = new QLabel("Drop or import CAD / mesh file", hdr_frame);
  cmd_mode_summary_->setProperty("role", "muted");
  hdr_v->addLayout(hdr_top);
  hdr_v->addWidget(cmd_mode_summary_);
  cmd_lay->addWidget(hdr_frame);

  cmd_mode_stack_ = new QStackedWidget(cmd_panel);
  connect(mode_group_, &QButtonGroup::idClicked, this, [this](int idx) {
    cmd_mode_stack_->setCurrentIndex(idx);
    refresh_pipeline_cards();
  });

  // Mode Page 0: Import
  auto* p_imp = new QWidget(cmd_mode_stack_);
  auto* l_imp = new QVBoxLayout(p_imp);
  auto* btn_imp_cad = new QPushButton("Import CAD / Mesh (Ctrl+I)...", p_imp);
  btn_imp_cad->setProperty("primary", true);
  auto* btn_open_prj = new QPushButton("Open Saved Project (Ctrl+O)...", p_imp);
  auto* btn_run_all0 = new QPushButton("Run Full Pipeline (F5)", p_imp);
  connect(btn_imp_cad, &QPushButton::clicked, this, &MainWindow::on_import);
  connect(btn_open_prj, &QPushButton::clicked, this, &MainWindow::on_open_project);
  connect(btn_run_all0, &QPushButton::clicked, this, &MainWindow::on_run_all);
  l_imp->addWidget(btn_imp_cad);
  l_imp->addWidget(btn_open_prj);
  l_imp->addWidget(btn_run_all0);
  l_imp->addStretch();
  cmd_mode_stack_->addWidget(p_imp);

  // Mode Page 1: Heal
  auto* p_heal = new QWidget(cmd_mode_stack_);
  auto* l_heal = new QVBoxLayout(p_heal);
  auto* heal_form = new QFormLayout();
  heal_tol_ = new QDoubleSpinBox(p_heal);
  heal_tol_->setDecimals(8); heal_tol_->setRange(1e-9, 1.0); heal_tol_->setValue(settings_.heal_tol);
  connect(heal_tol_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
    settings_.heal_tol = v; on_settings_changed(pipeline_state_, StepId::Heal); refresh_pipeline_cards(); mark_dirty();
  });
  heal_form->addRow("Tolerance:", heal_tol_);
  auto* btn_heal = new QPushButton("Execute Heal", p_heal);
  btn_heal->setProperty("primary", true);
  auto* btn_heal_from = new QPushButton("Run From Here -> Verify", p_heal);
  connect(btn_heal, &QPushButton::clicked, this, &MainWindow::on_heal);
  connect(btn_heal_from, &QPushButton::clicked, this, [this] { run_from_step(StepId::Heal); });
  l_heal->addLayout(heal_form);
  l_heal->addWidget(btn_heal);
  l_heal->addWidget(btn_heal_from);
  l_heal->addStretch();
  cmd_mode_stack_->addWidget(p_heal);

  // Mode Page 2: Imprint & Merge
  auto* p_impr = new QWidget(cmd_mode_stack_);
  auto* l_impr = new QVBoxLayout(p_impr);
  auto* imp_form = new QFormLayout();
  imprint_fuzzy_ = new QDoubleSpinBox(p_impr);
  imprint_fuzzy_->setDecimals(8); imprint_fuzzy_->setRange(0.0, 1.0); imprint_fuzzy_->setValue(settings_.imprint_fuzzy);
  connect(imprint_fuzzy_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
    settings_.imprint_fuzzy = v; on_settings_changed(pipeline_state_, StepId::Imprint); refresh_pipeline_cards(); mark_dirty();
  });
  overlap_policy_ = new QComboBox(p_impr);
  overlap_policy_->addItems({"error", "priority", "split", "ignore"});
  connect(overlap_policy_, &QComboBox::currentTextChanged, this, [this](const QString& t) {
    settings_.overlaps = t.toStdString(); on_settings_changed(pipeline_state_, StepId::Imprint); refresh_pipeline_cards(); mark_dirty();
  });
  imp_form->addRow("Fuzzy (0=auto):", imprint_fuzzy_);
  imp_form->addRow("Overlap Policy:", overlap_policy_);
  auto* btn_imp = new QPushButton("Execute Imprint && Merge", p_impr);
  btn_imp->setProperty("primary", true);
  auto* btn_imp_from = new QPushButton("Run From Here -> Verify", p_impr);
  connect(btn_imp, &QPushButton::clicked, this, &MainWindow::on_imprint);
  connect(btn_imp_from, &QPushButton::clicked, this, [this] { run_from_step(StepId::Imprint); });
  l_impr->addLayout(imp_form);
  l_impr->addWidget(btn_imp);
  l_impr->addWidget(btn_imp_from);
  l_impr->addStretch();
  cmd_mode_stack_->addWidget(p_impr);

  // Mode Page 3: Materials, BCs & Graveyard
  auto* p_mat = new QWidget(cmd_mode_stack_);
  auto* l_mat = new QVBoxLayout(p_mat);
  auto* mat_form = new QFormLayout();
  graveyard_cb_ = new QCheckBox("Enable Box Graveyard shell (3D preview)", p_mat);
  graveyard_margin_sb_ = new QDoubleSpinBox(p_mat);
  graveyard_margin_sb_->setDecimals(3); graveyard_margin_sb_->setRange(0.01, 5.0); graveyard_margin_sb_->setValue(settings_.gy_margin);
  graveyard_thick_sb_ = new QDoubleSpinBox(p_mat);
  graveyard_thick_sb_->setDecimals(3); graveyard_thick_sb_->setRange(0.01, 1e4); graveyard_thick_sb_->setValue(settings_.gy_thickness);
  auto update_gy_preview = [this] {
    settings_.graveyard = graveyard_cb_->isChecked();
    settings_.gy_margin = graveyard_margin_sb_->value();
    settings_.gy_thickness = graveyard_thick_sb_->value();
    if (settings_.graveyard) project_.enable_graveyard(settings_.gy_margin, 0.0, settings_.gy_thickness);
    else project_.disable_graveyard();
    viewport_->set_graveyard_preview(settings_.graveyard, settings_.gy_margin, settings_.gy_thickness);
    on_settings_changed(pipeline_state_, StepId::Materials);
    refresh_pipeline_cards(); mark_dirty();
  };
  connect(graveyard_cb_, &QCheckBox::toggled, this, update_gy_preview);
  connect(graveyard_margin_sb_, &QDoubleSpinBox::valueChanged, this, update_gy_preview);
  connect(graveyard_thick_sb_, &QDoubleSpinBox::valueChanged, this, update_gy_preview);
  mat_form->addRow("Margin frac:", graveyard_margin_sb_);
  mat_form->addRow("Thickness (cm):", graveyard_thick_sb_);
  auto* btn_open_mats = new QPushButton("Open Materials && BCs Table...", p_mat);
  btn_open_mats->setProperty("primary", true);
  connect(btn_open_mats, &QPushButton::clicked, this, [this] {
    if (tree_dock_) tree_dock_->show();
    if (explorer_tabs_) explorer_tabs_->setCurrentIndex(1);
  });
  l_mat->addWidget(btn_open_mats);
  l_mat->addWidget(graveyard_cb_);
  l_mat->addLayout(mat_form);
  l_mat->addStretch();
  cmd_mode_stack_->addWidget(p_mat);

  // Mode Page 4: Faceting & Mesh Size
  auto* p_fac = new QWidget(cmd_mode_stack_);
  auto* l_fac = new QVBoxLayout(p_fac);
  facet_preset_seg_ = new SegmentedControl({"Medium", "Coarse", "Fine", "Custom"}, p_fac);
  l_fac->addWidget(facet_preset_seg_);
  auto* fac_form = new QFormLayout();
  auto mark_fac_dirty = [this] { on_settings_changed(pipeline_state_, StepId::Facet); refresh_pipeline_cards(); mark_dirty(); };
  deflection_ = new QDoubleSpinBox(p_fac);
  deflection_->setDecimals(6); deflection_->setRange(0.0, 10.0); deflection_->setValue(settings_.deflection);
  connect(deflection_, &QDoubleSpinBox::valueChanged, this, [this, mark_fac_dirty](double v) { settings_.deflection = v; mark_fac_dirty(); });
  angular_deg_ = new QDoubleSpinBox(p_fac);
  angular_deg_->setRange(1.0, 60.0); angular_deg_->setValue(settings_.angular_deg);
  connect(angular_deg_, &QDoubleSpinBox::valueChanged, this, [this, mark_fac_dirty](double v) { settings_.angular_deg = v; mark_fac_dirty(); });
  min_mesh_size_ = new QDoubleSpinBox(p_fac);
  min_mesh_size_->setDecimals(5); min_mesh_size_->setRange(0.0, 1e5); min_mesh_size_->setValue(settings_.min_size);
  connect(min_mesh_size_, &QDoubleSpinBox::valueChanged, this, [this, mark_fac_dirty](double v) { settings_.min_size = v; mark_fac_dirty(); });
  max_mesh_size_ = new QDoubleSpinBox(p_fac);
  max_mesh_size_->setDecimals(5); max_mesh_size_->setRange(0.0, 1e5); max_mesh_size_->setValue(settings_.max_size);
  connect(max_mesh_size_, &QDoubleSpinBox::valueChanged, this, [this, mark_fac_dirty](double v) { settings_.max_size = v; mark_fac_dirty(); });
  connect(facet_preset_seg_, &SegmentedControl::current_index_changed, this, [this](int idx) {
    if (idx <= 2) { const auto p = facet_preset_values(idx); deflection_->setValue(p.deflection); angular_deg_->setValue(p.angular_deg); }
  });
  fac_form->addRow("Deflection:", deflection_);
  fac_form->addRow("Angular (deg):", angular_deg_);
  fac_form->addRow("Min size:", min_mesh_size_);
  fac_form->addRow("Max size:", max_mesh_size_);
  l_fac->addLayout(fac_form);

  local_override_lbl_ = new QLabel("0 active override(s) — edit in Properties", p_fac);
  local_override_lbl_->setProperty("role", "muted");
  override_chips_box_ = new QWidget(p_fac);
  override_chips_lay_ = new QVBoxLayout(override_chips_box_);
  override_chips_lay_->setContentsMargins(0, 0, 0, 0);
  override_chips_lay_->setSpacing(2);
  auto* btn_fac = new QPushButton("Execute Facet", p_fac);
  btn_fac->setProperty("primary", true);
  auto* btn_fac_from = new QPushButton("Facet + Verify", p_fac);
  connect(btn_fac, &QPushButton::clicked, this, &MainWindow::on_facet);
  connect(btn_fac_from, &QPushButton::clicked, this, [this] { run_from_step(StepId::Facet); });
  l_fac->addWidget(local_override_lbl_);
  l_fac->addWidget(override_chips_box_);
  l_fac->addWidget(btn_fac);
  l_fac->addWidget(btn_fac_from);
  l_fac->addStretch();
  cmd_mode_stack_->addWidget(p_fac);

  // Mode Page 5: Verify & Export
  auto* p_ver = new QWidget(cmd_mode_stack_);
  auto* l_ver = new QVBoxLayout(p_ver);
  auto* ver_form = new QFormLayout();
  ray_samples_ = new QSpinBox(p_ver);
  ray_samples_->setRange(0, 100000); ray_samples_->setValue(static_cast<int>(settings_.ray_samples));
  connect(ray_samples_, &QSpinBox::valueChanged, this, [this](int v) {
    settings_.ray_samples = static_cast<std::size_t>(v);
    on_settings_changed(pipeline_state_, StepId::Verify); refresh_pipeline_cards(); mark_dirty();
  });
  ver_form->addRow("Ray samples:", ray_samples_);
  auto* btn_ver = new QPushButton("Verify Watertightness (F7)", p_ver);
  auto* btn_exp = new QPushButton("Export DAGMC .h5m (Ctrl+E)...", p_ver);
  btn_exp->setProperty("primary", true);
  auto* exp_row = new QHBoxLayout();
  auto* btn_rec = new QPushButton("Save Recipe", p_ver);
  auto* btn_py = new QPushButton("Export Python", p_ver);
  connect(btn_ver, &QPushButton::clicked, this, &MainWindow::on_verify);
  connect(btn_exp, &QPushButton::clicked, this, &MainWindow::on_export_h5m);
  connect(btn_rec, &QPushButton::clicked, this, &MainWindow::on_save_recipe);
  connect(btn_py, &QPushButton::clicked, this, &MainWindow::on_export_python);
  exp_row->addWidget(btn_rec);
  exp_row->addWidget(btn_py);
  l_ver->addLayout(ver_form);
  l_ver->addWidget(btn_ver);
  l_ver->addWidget(btn_exp);
  l_ver->addLayout(exp_row);
  l_ver->addStretch();
  cmd_mode_stack_->addWidget(p_ver);

  cmd_lay->addWidget(cmd_mode_stack_, 1);
  pipe_dock_->setWidget(cmd_panel);
  addDockWidget(Qt::RightDockWidgetArea, pipe_dock_);

  // Bottom Dock: Coreform Cubit-style Command Line (always visible by default, docked under 3D viewport)
  cmd_dock_ = new QDockWidget("Command Line", this);
  cmd_dock_->setObjectName("CommandLineDock");
  cmd_dock_->setTitleBarWidget(new DockTitleBar("Command Line", cmd_dock_));
  command_dock_ = new CommandDockWidget(cmd_dock_);
  connect(command_dock_, &CommandDockWidget::command_requested, this,
          [this](const QString& cmd) { execute_command(cmd, true); });
  connect(command_dock_, &CommandDockWidget::script_requested, this, &MainWindow::enqueue_commands);
  connect(command_dock_, &CommandDockWidget::error_logged, this, [this] {
    if (cmd_dock_) cmd_dock_->show();
    if (toast_) toast_->show_message("Operation error — check Command Line / Problems", true);
  });
  connect(command_dock_, &CommandDockWidget::diagnostic_activated, this,
          [this](std::uint32_t, Vec3 location) { viewport_->focus_point(location); });
  cmd_dock_->setWidget(command_dock_);
  addDockWidget(Qt::BottomDockWidgetArea, cmd_dock_);
}

}  // namespace cad2dagmc::gui
