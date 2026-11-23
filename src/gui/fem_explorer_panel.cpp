// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/fem_explorer_panel.hpp"

#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace meshx::gui {

FemExplorerPanel::FemExplorerPanel(QWidget* parent) : QWidget(parent) {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(4, 4, 4, 4);
  tabs_ = new QTabWidget(this);

  // Tab 0: Element Blocks
  auto* blk_tab = new QWidget(tabs_);
  auto* blk_lay = new QVBoxLayout(blk_tab);
  blk_lay->setContentsMargins(6, 6, 6, 6);
  blk_lay->setSpacing(6);

  blocks_tree_ = new QTreeWidget(blk_tab);
  blocks_tree_->setHeaderLabels({"Blk", "Volume / Name", "Material", "Tets", "Min SJ"});
  blocks_tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  blocks_tree_->setAlternatingRowColors(true);
  blocks_tree_->setRootIsDecorated(false);
  blocks_tree_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  blocks_tree_->header()->setSectionResizeMode(1, QHeaderView::Stretch);
  blocks_tree_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  blocks_tree_->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  blocks_tree_->header()->setSectionResizeMode(4, QHeaderView::ResizeToContents);

  connect(blocks_tree_, &QTreeWidget::itemSelectionChanged, this, [this] {
    std::set<std::uint32_t> vols;
    for (QTreeWidgetItem* it : blocks_tree_->selectedItems()) {
      vols.insert(it->data(0, Qt::UserRole).toUInt());
    }
    emit volumes_selected(vols);
  });
  connect(blocks_tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* it, int col) {
    if (col != 0 || !it) return;
    const std::uint32_t vid = it->data(0, Qt::UserRole).toUInt();
    emit volume_visibility_toggled(vid, it->checkState(0) == Qt::Checked);
  });

  auto* blk_box = new QGroupBox("Assign Block to Selected", blk_tab);
  auto* blk_form = new QFormLayout(blk_box);
  block_id_sb_ = new QSpinBox(blk_box);
  block_id_sb_->setRange(1, 999999);
  block_id_sb_->setValue(1);
  block_name_ed_ = new QLineEdit(blk_box);
  block_name_ed_->setPlaceholderText("e.g. fuel_block");
  auto* btn_apply_blk = new QPushButton("Apply Block", blk_box);
  connect(btn_apply_blk, &QPushButton::clicked, this, [this] {
    emit block_assign_requested(static_cast<std::uint32_t>(block_id_sb_->value()),
                                block_name_ed_->text().trimmed());
  });
  blk_form->addRow("Block ID:", block_id_sb_);
  blk_form->addRow("Block Name:", block_name_ed_);
  blk_form->addRow(btn_apply_blk);

  blk_lay->addWidget(blocks_tree_, 1);
  blk_lay->addWidget(blk_box);
  tabs_->addTab(blk_tab, "Blocks");

  // Tab 1: Sidesets & Nodesets
  auto* sets_tab = new QWidget(tabs_);
  auto* sets_lay = new QVBoxLayout(sets_tab);
  sets_lay->setContentsMargins(6, 6, 6, 6);
  sets_lay->setSpacing(6);

  sidesets_tree_ = new QTreeWidget(sets_tab);
  sidesets_tree_->setHeaderLabels({"ID", "Sideset", "BC Type", "Surfaces"});
  sidesets_tree_->setRootIsDecorated(false);
  sidesets_tree_->setAlternatingRowColors(true);
  sidesets_tree_->header()->setSectionResizeMode(1, QHeaderView::Stretch);

  nodesets_tree_ = new QTreeWidget(sets_tab);
  nodesets_tree_->setHeaderLabels({"ID", "Nodeset", "Nodes"});
  nodesets_tree_->setRootIsDecorated(false);
  nodesets_tree_->setAlternatingRowColors(true);
  nodesets_tree_->header()->setSectionResizeMode(1, QHeaderView::Stretch);

  auto* set_box = new QGroupBox("Create Sideset / Nodeset", sets_tab);
  auto* set_form = new QFormLayout(set_box);
  ss_name_ed_ = new QLineEdit(set_box);
  ss_name_ed_->setPlaceholderText("e.g. inlet_convection");
  ss_bc_cb_ = new QComboBox(set_box);
  ss_bc_cb_->addItems({"Dirichlet", "Neumann", "Convection", "Symmetry", "Interface"});
  auto* btn_row1 = new QHBoxLayout();
  auto* btn_ss_surf = new QPushButton("Sideset (Sel Surf)", set_box);
  auto* btn_ns_surf = new QPushButton("Nodeset (Sel Surf)", set_box);
  connect(btn_ss_surf, &QPushButton::clicked, this, [this] {
    emit sideset_from_surfaces_requested(ss_name_ed_->text().trimmed(), ss_bc_cb_->currentText());
  });
  connect(btn_ns_surf, &QPushButton::clicked, this, [this] {
    emit nodeset_from_surfaces_requested(ss_name_ed_->text().trimmed());
  });
  btn_row1->addWidget(btn_ss_surf);
  btn_row1->addWidget(btn_ns_surf);

  auto* plane_row = new QHBoxLayout();
  plane_axis_cb_ = new QComboBox(set_box);
  plane_axis_cb_->addItems({"X =", "Y =", "Z ="});
  plane_off_sb_ = new QDoubleSpinBox(set_box);
  plane_off_sb_->setRange(-1e5, 1e5);
  plane_off_sb_->setDecimals(3);
  auto* btn_ss_plane = new QPushButton("By Plane", set_box);
  connect(btn_ss_plane, &QPushButton::clicked, this, [this] {
    emit sideset_from_plane_requested(plane_axis_cb_->currentIndex(), plane_off_sb_->value(),
                                      ss_name_ed_->text().trimmed(), ss_bc_cb_->currentText());
  });
  plane_row->addWidget(plane_axis_cb_);
  plane_row->addWidget(plane_off_sb_, 1);
  plane_row->addWidget(btn_ss_plane);

  auto* btn_clear_sets = new QPushButton("Clear All FEM Sets", set_box);
  connect(btn_clear_sets, &QPushButton::clicked, this, &FemExplorerPanel::clear_fem_sets_requested);

  set_form->addRow("Name:", ss_name_ed_);
  set_form->addRow("BC Type:", ss_bc_cb_);
  set_form->addRow(btn_row1);
  set_form->addRow("Plane:", plane_row);
  set_form->addRow(btn_clear_sets);

  sets_lay->addWidget(new QLabel("Sidesets (2D Boundary Tags):", sets_tab));
  sets_lay->addWidget(sidesets_tree_, 1);
  sets_lay->addWidget(new QLabel("Nodesets (0D Node Sets):", sets_tab));
  sets_lay->addWidget(nodesets_tree_, 1);
  sets_lay->addWidget(set_box);
  tabs_->addTab(sets_tab, "Sets");

  // Tab 2: Entity-Restricted Sizing Fields
  auto* fld_tab = new QWidget(tabs_);
  auto* fld_lay = new QVBoxLayout(fld_tab);
  fld_lay->setContentsMargins(6, 6, 6, 6);
  fld_lay->setSpacing(6);

  fields_tree_ = new QTreeWidget(fld_tab);
  fields_tree_->setHeaderLabels({"Target", "ID", "Min Size", "Max Size"});
  fields_tree_->setRootIsDecorated(false);
  fields_tree_->setAlternatingRowColors(true);

  auto* fld_box = new QGroupBox("Entity-Restricted Gmsh Sizing", fld_tab);
  auto* fld_form = new QFormLayout(fld_box);
  field_kind_cb_ = new QComboBox(fld_box);
  field_kind_cb_->addItems({"Volume", "Surface", "Curve"});
  field_id_sb_ = new QSpinBox(fld_box);
  field_id_sb_->setRange(1, 999999);
  field_min_sb_ = new QDoubleSpinBox(fld_box);
  field_min_sb_->setRange(0.0, 1e5);
  field_min_sb_->setDecimals(4);
  field_max_sb_ = new QDoubleSpinBox(fld_box);
  field_max_sb_->setRange(0.0, 1e5);
  field_max_sb_->setDecimals(4);
  field_max_sb_->setValue(0.5);

  auto* fld_btns = new QHBoxLayout();
  auto* btn_add_fld = new QPushButton("Apply Field", fld_box);
  auto* btn_clr_fld = new QPushButton("Clear Fields", fld_box);
  connect(btn_add_fld, &QPushButton::clicked, this, [this] {
    emit sizing_field_requested(field_kind_cb_->currentText(),
                                static_cast<std::uint32_t>(field_id_sb_->value()),
                                field_min_sb_->value(), field_max_sb_->value());
  });
  connect(btn_clr_fld, &QPushButton::clicked, this, &FemExplorerPanel::clear_sizing_fields_requested);
  fld_btns->addWidget(btn_add_fld);
  fld_btns->addWidget(btn_clr_fld);

  fld_form->addRow("Entity Type:", field_kind_cb_);
  fld_form->addRow("Entity ID:", field_id_sb_);
  fld_form->addRow("Min Edge:", field_min_sb_);
  fld_form->addRow("Max Edge:", field_max_sb_);
  fld_form->addRow(fld_btns);

  fld_lay->addWidget(fields_tree_, 1);
  fld_lay->addWidget(fld_box);
  tabs_->addTab(fld_tab, "Fields");

  root->addWidget(tabs_);
}

void FemExplorerPanel::refresh(const ProjectSnapshot& snap,
                               const std::set<std::uint32_t>& hidden_volumes) {
  blocks_tree_->blockSignals(true);
  blocks_tree_->clear();
  for (const auto& v : snap.volumes) {
    auto it = snap.fem_blocks.find(v.id);
    const std::uint32_t bid = (it != snap.fem_blocks.end()) ? it->second.block_id : v.id;
    const QString name = (it != snap.fem_blocks.end() && !it->second.name.empty())
                             ? QString::fromStdString(it->second.name)
                             : QString::fromStdString(v.name.empty() ? ("vol_" + std::to_string(v.id)) : v.name);
    const QString tets = (it != snap.fem_blocks.end()) ? QString::number(it->second.tet_count) : "—";
    const QString sj = (it != snap.fem_blocks.end() && it->second.tet_count > 0)
                           ? QString::number(it->second.min_scaled_jacobian, 'f', 3)
                           : "—";
    auto* item = new QTreeWidgetItem(blocks_tree_,
                                     {QString::number(bid), name,
                                      QString::fromStdString(v.material), tets, sj});
    item->setData(0, Qt::UserRole, v.id);
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    item->setCheckState(0, hidden_volumes.count(v.id) == 0 ? Qt::Checked : Qt::Unchecked);
  }
  blocks_tree_->blockSignals(false);

  sidesets_tree_->clear();
  for (const auto& ss : snap.sidesets) {
    QStringList sids;
    for (std::uint32_t sid : ss.surface_ids) sids.append(QString::number(sid));
    new QTreeWidgetItem(sidesets_tree_,
                        {QString::number(ss.id), QString::fromStdString(ss.name),
                         QString::fromStdString(ss.bc_type), sids.join(", ")});
  }

  nodesets_tree_->clear();
  for (const auto& ns : snap.nodesets) {
    new QTreeWidgetItem(nodesets_tree_,
                        {QString::number(ns.id), QString::fromStdString(ns.name),
                         QString::number(ns.node_indices.size())});
  }

  fields_tree_->clear();
  auto add_rows = [&](const char* kind, const std::map<std::uint32_t, api::MeshSizeOverride>& m) {
    for (const auto& [id, ov] : m) {
      new QTreeWidgetItem(fields_tree_,
                          {kind, QString::number(id), QString::number(ov.min_size, 'g', 4),
                           QString::number(ov.max_size, 'g', 4)});
    }
  };
  add_rows("Volume", snap.vol_mesh_sizes);
  add_rows("Surface", snap.surf_mesh_sizes);
  add_rows("Curve", snap.curve_mesh_sizes);
}

}  // namespace meshx::gui
