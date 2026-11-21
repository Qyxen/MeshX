// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/properties_panel.hpp"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QStyle>
#include <QVBoxLayout>

namespace cad2dagmc::gui {

namespace {
void update_valid_badge(QLabel* lbl, const QString& text) {
  const int len = text.trimmed().toUtf8().size();
  const char* role = (len == 0) ? "warn" : ((len > 27) ? "error" : "pass");
  lbl->setText(len == 0 ? "Unassigned"
                        : (len > 27 ? QString("%1/27 (>27ch!)").arg(len)
                                    : QString("%1/27 OK").arg(len)));
  lbl->setProperty("role", role);
  lbl->style()->unpolish(lbl);
  lbl->style()->polish(lbl);
}
}  // namespace

PropertiesPanel::PropertiesPanel(QWidget* parent) : QWidget(parent) {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(8, 8, 8, 8);
  root->setSpacing(6);

  title_lbl_ = new QLabel("Inspector — Project Summary", this);
  title_lbl_->setStyleSheet("font-weight: 600;");
  root->addWidget(title_lbl_);

  stack_ = new QStackedWidget(this);
  root->addWidget(stack_, 1);

  // Page 0: Project Summary (No Selection)
  auto* p0 = new QWidget(stack_);
  auto* f0 = new QFormLayout(p0);
  f0->setSpacing(4);
  sum_vols_lbl_ = new QLabel("0", p0);
  sum_surfs_lbl_ = new QLabel("0", p0);
  sum_tris_lbl_ = new QLabel("0", p0);
  sum_unassigned_lbl_ = new QLabel("0", p0);
  sum_overrides_lbl_ = new QLabel("0", p0);
  f0->addRow("Units:", new QLabel("cm (DAGMC standard)", p0));
  f0->addRow("Volumes:", sum_vols_lbl_);
  f0->addRow("Surfaces:", sum_surfs_lbl_);
  f0->addRow("Triangles:", sum_tris_lbl_);
  f0->addRow("Unassigned Mats:", sum_unassigned_lbl_);
  f0->addRow("Mesh Overrides:", sum_overrides_lbl_);
  stack_->addWidget(p0);

  // Page 1: Single Volume
  auto* p1 = new QWidget(stack_);
  auto* f1 = new QFormLayout(p1);
  f1->setSpacing(4);
  v1_id_lbl_ = new QLabel("—", p1);
  v1_name_edit_ = new QLineEdit(p1);
  connect(v1_name_edit_, &QLineEdit::editingFinished, this, [this] {
    if (current_ids_.size() == 1 && !v1_name_edit_->text().trimmed().isEmpty()) {
      emit volume_rename_requested(current_ids_.front(), v1_name_edit_->text().trimmed());
    }
  });

  auto* mat1_row = new QHBoxLayout();
  v1_mat_combo_ = new QComboBox(p1);
  v1_mat_combo_->setEditable(true);
  v1_mat_valid_ = new QLabel("0/27", p1);
  auto* v1_apply = new QPushButton("Apply", p1);
  mat1_row->addWidget(v1_mat_combo_, 1);
  mat1_row->addWidget(v1_apply);
  connect(v1_mat_combo_, &QComboBox::editTextChanged, this, [this](const QString& t) {
    update_valid_badge(v1_mat_valid_, t);
  });
  connect(v1_apply, &QPushButton::clicked, this, [this] {
    const QString m = v1_mat_combo_->currentText().trimmed();
    if (!current_ids_.empty() && !m.isEmpty() && m.toUtf8().size() <= 27) {
      emit material_assign_requested(current_ids_, m);
    }
  });

  v1_vol_lbl_ = new QLabel("—", p1);
  v1_bbox_lbl_ = new QLabel("—", p1);
  v1_surfs_lbl_ = new QLabel("—", p1);

  auto* mesh1_row = new QHBoxLayout();
  v1_min_sb_ = new QDoubleSpinBox(p1);
  v1_min_sb_->setDecimals(4);
  v1_min_sb_->setRange(0.0, 1e5);
  v1_min_sb_->setPrefix("min:");
  v1_max_sb_ = new QDoubleSpinBox(p1);
  v1_max_sb_->setDecimals(4);
  v1_max_sb_->setRange(0.0, 1e5);
  v1_max_sb_->setPrefix("max:");
  auto* v1_mesh_btn = new QPushButton("Set", p1);
  mesh1_row->addWidget(v1_min_sb_, 1);
  mesh1_row->addWidget(v1_max_sb_, 1);
  mesh1_row->addWidget(v1_mesh_btn);
  connect(v1_mesh_btn, &QPushButton::clicked, this, [this] {
    if (!current_ids_.empty()) {
      emit local_mesh_size_requested(current_ids_, v1_min_sb_->value(), v1_max_sb_->value());
    }
  });

  f1->addRow("Volume ID:", v1_id_lbl_);
  f1->addRow("Name:", v1_name_edit_);
  f1->addRow("Material:", mat1_row);
  f1->addRow("DAGMC Tag:", v1_mat_valid_);
  f1->addRow("Volume (cm³):", v1_vol_lbl_);
  f1->addRow("Size (XYZ):", v1_bbox_lbl_);
  f1->addRow("Surfaces:", v1_surfs_lbl_);
  f1->addRow("Facet Override:", mesh1_row);
  stack_->addWidget(p1);

  // Page 2: Multi-Volume
  auto* p2 = new QWidget(stack_);
  auto* f2 = new QFormLayout(p2);
  f2->setSpacing(4);
  vm_count_lbl_ = new QLabel("0 volumes", p2);
  vm_vol_lbl_ = new QLabel("—", p2);
  vm_surfs_lbl_ = new QLabel("—", p2);
  auto* matm_row = new QHBoxLayout();
  vm_mat_combo_ = new QComboBox(p2);
  vm_mat_combo_->setEditable(true);
  auto* vm_apply = new QPushButton("Assign All", p2);
  matm_row->addWidget(vm_mat_combo_, 1);
  matm_row->addWidget(vm_apply);
  connect(vm_apply, &QPushButton::clicked, this, [this] {
    const QString m = vm_mat_combo_->currentText().trimmed();
    if (!current_ids_.empty() && !m.isEmpty() && m.toUtf8().size() <= 27) {
      emit material_assign_requested(current_ids_, m);
    }
  });
  auto* meshm_row = new QHBoxLayout();
  vm_min_sb_ = new QDoubleSpinBox(p2);
  vm_min_sb_->setDecimals(4);
  vm_min_sb_->setRange(0.0, 1e5);
  vm_min_sb_->setPrefix("min:");
  vm_max_sb_ = new QDoubleSpinBox(p2);
  vm_max_sb_->setDecimals(4);
  vm_max_sb_->setRange(0.0, 1e5);
  vm_max_sb_->setPrefix("max:");
  auto* vm_mesh_btn = new QPushButton("Set All", p2);
  meshm_row->addWidget(vm_min_sb_, 1);
  meshm_row->addWidget(vm_max_sb_, 1);
  meshm_row->addWidget(vm_mesh_btn);
  connect(vm_mesh_btn, &QPushButton::clicked, this, [this] {
    if (!current_ids_.empty()) {
      emit local_mesh_size_requested(current_ids_, vm_min_sb_->value(), vm_max_sb_->value());
    }
  });
  f2->addRow("Selected:", vm_count_lbl_);
  f2->addRow("Bulk Material:", matm_row);
  f2->addRow("Total Volume:", vm_vol_lbl_);
  f2->addRow("Adj Surfaces:", vm_surfs_lbl_);
  f2->addRow("Facet Override:", meshm_row);
  stack_->addWidget(p2);

  // Page 3: Surface
  auto* p3 = new QWidget(stack_);
  auto* f3 = new QFormLayout(p3);
  f3->setSpacing(4);
  sf_id_lbl_ = new QLabel("—", p3);
  sf_area_lbl_ = new QLabel("—", p3);
  sf_bc_combo_ = new QComboBox(p3);
  sf_bc_combo_->addItems({"none", "reflecting", "vacuum", "white"});
  connect(sf_bc_combo_, &QComboBox::textActivated, this, [this](const QString& t) {
    if (current_surface_id_ != 0) {
      emit surface_bc_assign_requested(current_surface_id_, t == "none" ? "" : t);
    }
  });
  auto* link_row = new QHBoxLayout();
  sf_fwd_btn_ = new QPushButton("Fwd: —", p3);
  sf_rev_btn_ = new QPushButton("Rev: —", p3);
  link_row->addWidget(sf_fwd_btn_);
  link_row->addWidget(sf_rev_btn_);
  connect(sf_fwd_btn_, &QPushButton::clicked, this, [this] {
    if (current_fwd_vol_ != 0) emit jump_to_volume_requested(current_fwd_vol_);
  });
  connect(sf_rev_btn_, &QPushButton::clicked, this, [this] {
    if (current_rev_vol_ != 0) emit jump_to_volume_requested(current_rev_vol_);
  });
  auto* meshs_row = new QHBoxLayout();
  sf_min_sb_ = new QDoubleSpinBox(p3);
  sf_min_sb_->setDecimals(4);
  sf_min_sb_->setRange(0.0, 1e5);
  sf_min_sb_->setPrefix("min:");
  sf_max_sb_ = new QDoubleSpinBox(p3);
  sf_max_sb_->setDecimals(4);
  sf_max_sb_->setRange(0.0, 1e5);
  sf_max_sb_->setPrefix("max:");
  auto* sf_mesh_btn = new QPushButton("Set", p3);
  meshs_row->addWidget(sf_min_sb_, 1);
  meshs_row->addWidget(sf_max_sb_, 1);
  meshs_row->addWidget(sf_mesh_btn);
  connect(sf_mesh_btn, &QPushButton::clicked, this, [this] {
    if (current_surface_id_ != 0) {
      emit surface_mesh_size_requested(current_surface_id_, sf_min_sb_->value(),
                                       sf_max_sb_->value());
    }
  });
  f3->addRow("Surface ID:", sf_id_lbl_);
  f3->addRow("Boundary Cond:", sf_bc_combo_);
  f3->addRow("Area (cm²):", sf_area_lbl_);
  f3->addRow("Parent Vols:", link_row);
  f3->addRow("Facet Override:", meshs_row);
  stack_->addWidget(p3);

  set_known_materials({"steel", "water", "uo2", "zircaloy", "graphite",
                       "copper", "tungsten", "vacuum"});
}

void PropertiesPanel::set_known_materials(const QStringList& materials) {
  for (QComboBox* cb : {v1_mat_combo_, vm_mat_combo_}) {
    if (!cb) continue;
    const QString cur = cb->currentText();
    cb->blockSignals(true);
    cb->clear();
    cb->addItems(materials);
    cb->setEditText(cur);
    cb->blockSignals(false);
  }
}

void PropertiesPanel::set_project_summary(const ProjectSnapshot& snap) {
  sum_vols_lbl_->setText(QString::number(snap.volumes.size()));
  sum_surfs_lbl_->setText(QString::number(snap.surfaces.size()));
  sum_tris_lbl_->setText(QString::number(snap.triangle_count));
  std::size_t un = 0;
  for (const auto& v : snap.volumes) {
    if (v.material.empty()) ++un;
  }
  sum_unassigned_lbl_->setText(QString::number(un));
  sum_overrides_lbl_->setText(
      QString::number(snap.vol_mesh_sizes.size() + snap.surf_mesh_sizes.size()));
}

void PropertiesPanel::set_surface_selection(
    const api::SurfaceSummary& surf,
    const std::map<std::uint32_t, api::MeshSizeOverride>& surf_overrides) {
  current_ids_.clear();
  current_surface_id_ = surf.id;
  current_fwd_vol_ = surf.fwd_vol;
  current_rev_vol_ = surf.rev_vol;
  title_lbl_->setText(QString("Inspector — Surface #%1").arg(surf.id));
  sf_id_lbl_->setText(QString("#%1").arg(surf.id));
  sf_area_lbl_->setText(QString::number(surf.area, 'g', 6));
  sf_bc_combo_->blockSignals(true);
  sf_bc_combo_->setCurrentText(surf.bc.empty() ? "none" : QString::fromStdString(surf.bc));
  sf_bc_combo_->blockSignals(false);
  sf_fwd_btn_->setText(surf.fwd_vol ? QString("Fwd Vol #%1").arg(surf.fwd_vol) : "Fwd: none");
  sf_fwd_btn_->setEnabled(surf.fwd_vol != 0);
  sf_rev_btn_->setText(surf.rev_vol ? QString("Rev Vol #%1").arg(surf.rev_vol) : "Rev: none");
  sf_rev_btn_->setEnabled(surf.rev_vol != 0);
  if (auto it = surf_overrides.find(surf.id); it != surf_overrides.end()) {
    sf_min_sb_->setValue(it->second.min_size);
    sf_max_sb_->setValue(it->second.max_size);
  } else {
    sf_min_sb_->setValue(0.0);
    sf_max_sb_->setValue(0.0);
  }
  stack_->setCurrentIndex(3);
}

void PropertiesPanel::set_selection(
    const std::vector<api::VolumeSummary>& selected_volumes,
    std::size_t adjacent_surfaces,
    const std::map<std::uint32_t, api::MeshSizeOverride>& overrides) {
  current_surface_id_ = 0;
  current_ids_.clear();
  for (const auto& v : selected_volumes) current_ids_.push_back(v.id);

  if (selected_volumes.empty()) {
    title_lbl_->setText("Inspector — Project Summary");
    stack_->setCurrentIndex(0);
    return;
  }

  if (selected_volumes.size() == 1) {
    const auto& v = selected_volumes.front();
    title_lbl_->setText("Inspector — Volume #" + QString::number(v.id));
    v1_id_lbl_->setText(QString("#%1").arg(v.id));
    v1_name_edit_->setText(QString::fromStdString(v.name));
    v1_mat_combo_->setEditText(QString::fromStdString(v.material));
    update_valid_badge(v1_mat_valid_, v1_mat_combo_->currentText());
    v1_vol_lbl_->setText(QString::number(v.volume, 'g', 6));
    if (!v.bbox.empty()) {
      const Vec3 ext = v.bbox.hi - v.bbox.lo;
      v1_bbox_lbl_->setText(QString("%1 × %2 × %3")
                                .arg(ext.x, 0, 'g', 4)
                                .arg(ext.y, 0, 'g', 4)
                                .arg(ext.z, 0, 'g', 4));
    } else {
      v1_bbox_lbl_->setText("—");
    }
    v1_surfs_lbl_->setText(QString::number(adjacent_surfaces));
    if (auto it = overrides.find(v.id); it != overrides.end()) {
      v1_min_sb_->setValue(it->second.min_size);
      v1_max_sb_->setValue(it->second.max_size);
    } else {
      v1_min_sb_->setValue(0.0);
      v1_max_sb_->setValue(0.0);
    }
    stack_->setCurrentIndex(1);
    return;
  }

  double total_vol = 0.0;
  for (const auto& v : selected_volumes) total_vol += v.volume;
  title_lbl_->setText(
      QString("Inspector — %1 Volumes Selected").arg(selected_volumes.size()));
  vm_count_lbl_->setText(QString("%1 volumes").arg(selected_volumes.size()));
  vm_vol_lbl_->setText(QString::number(total_vol, 'g', 6) + " (sum)");
  vm_surfs_lbl_->setText(QString::number(adjacent_surfaces));
  vm_min_sb_->setValue(0.0);
  vm_max_sb_->setValue(0.0);
  stack_->setCurrentIndex(2);
}

}  // namespace cad2dagmc::gui
