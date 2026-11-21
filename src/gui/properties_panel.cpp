// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/properties_panel.hpp"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace cad2dagmc::gui {

PropertiesPanel::PropertiesPanel(QWidget* parent) : QWidget(parent) {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(6, 6, 6, 6);
  root->setSpacing(6);

  title_lbl_ = new QLabel("Properties — No Selection", this);
  title_lbl_->setStyleSheet("font-weight: 600;");
  root->addWidget(title_lbl_);

  auto* form = new QFormLayout();
  form->setSpacing(4);
  id_lbl_ = new QLabel("—", this);
  vol_lbl_ = new QLabel("—", this);
  bbox_lbl_ = new QLabel("—", this);
  surf_lbl_ = new QLabel("—", this);

  auto* mat_row = new QHBoxLayout();
  mat_row->setContentsMargins(0, 0, 0, 0);
  mat_row->setSpacing(4);
  mat_edit_ = new QLineEdit(this);
  mat_edit_->setPlaceholderText("material name...");
  mat_edit_->setEnabled(false);
  apply_btn_ = new QPushButton("Apply", this);
  apply_btn_->setEnabled(false);
  mat_row->addWidget(mat_edit_, 1);
  mat_row->addWidget(apply_btn_);

  form->addRow("ID:", id_lbl_);
  form->addRow("Material:", mat_row);
  form->addRow("Volume:", vol_lbl_);
  form->addRow("Size (XYZ):", bbox_lbl_);
  form->addRow("Surfaces:", surf_lbl_);

  auto* mesh_row = new QHBoxLayout();
  mesh_row->setContentsMargins(0, 0, 0, 0);
  mesh_row->setSpacing(4);
  local_min_ = new QDoubleSpinBox(this);
  local_min_->setDecimals(4);
  local_min_->setRange(0.0, 1e5);
  local_min_->setPrefix("min:");
  local_min_->setEnabled(false);
  local_max_ = new QDoubleSpinBox(this);
  local_max_->setDecimals(4);
  local_max_->setRange(0.0, 1e5);
  local_max_->setPrefix("max:");
  local_max_->setEnabled(false);
  local_mesh_btn_ = new QPushButton("Set", this);
  local_mesh_btn_->setEnabled(false);
  mesh_row->addWidget(local_min_, 1);
  mesh_row->addWidget(local_max_, 1);
  mesh_row->addWidget(local_mesh_btn_);
  form->addRow("Local Mesh:", mesh_row);

  root->addLayout(form);
  root->addStretch();

  auto emit_assign = [this] {
    const QString m = mat_edit_->text().trimmed();
    if (!current_ids_.empty() && !m.isEmpty()) {
      emit material_assign_requested(current_ids_, m);
    }
  };
  connect(apply_btn_, &QPushButton::clicked, this, emit_assign);
  connect(mat_edit_, &QLineEdit::returnPressed, this, emit_assign);
  connect(local_mesh_btn_, &QPushButton::clicked, this, [this] {
    if (current_surface_id_ != 0) {
      emit surface_mesh_size_requested(current_surface_id_, local_min_->value(),
                                       local_max_->value());
    } else if (!current_ids_.empty()) {
      emit local_mesh_size_requested(current_ids_, local_min_->value(), local_max_->value());
    }
  });
}

void PropertiesPanel::set_surface_selection(
    const api::SurfaceSummary& surf,
    const std::map<std::uint32_t, api::MeshSizeOverride>& surf_overrides) {
  current_ids_.clear();
  current_surface_id_ = surf.id;
  title_lbl_->setText(QString("Properties — Surface #%1").arg(surf.id));
  id_lbl_->setText(QString("Surf #%1").arg(surf.id));
  mat_edit_->setText(surf.bc.empty() ? "none" : QString::fromStdString(surf.bc));
  mat_edit_->setEnabled(false);
  apply_btn_->setEnabled(false);
  vol_lbl_->setText(QString("%1 (area)").arg(surf.area, 0, 'g', 6));
  bbox_lbl_->setText(QString("Fwd #%1 / Rev #%2").arg(surf.fwd_vol).arg(surf.rev_vol));
  surf_lbl_->setText(surf.bc.empty() ? "Interior / Exterior" : QString::fromStdString(surf.bc));
  local_min_->setEnabled(true);
  local_max_->setEnabled(true);
  local_mesh_btn_->setEnabled(true);
  if (auto it = surf_overrides.find(surf.id); it != surf_overrides.end()) {
    local_min_->setValue(it->second.min_size);
    local_max_->setValue(it->second.max_size);
  } else {
    local_min_->setValue(0.0);
    local_max_->setValue(0.0);
  }
}

void PropertiesPanel::set_selection(
    const std::vector<api::VolumeSummary>& selected_volumes,
    std::size_t adjacent_surfaces,
    const std::map<std::uint32_t, api::MeshSizeOverride>& overrides) {
  current_surface_id_ = 0;
  current_ids_.clear();
  for (const auto& v : selected_volumes) current_ids_.push_back(v.id);

  if (selected_volumes.empty()) {
    title_lbl_->setText("Properties — No Selection");
    id_lbl_->setText("—");
    vol_lbl_->setText("—");
    bbox_lbl_->setText("—");
    surf_lbl_->setText("—");
    mat_edit_->clear();
    mat_edit_->setEnabled(false);
    apply_btn_->setEnabled(false);
    local_min_->setValue(0.0);
    local_max_->setValue(0.0);
    local_min_->setEnabled(false);
    local_max_->setEnabled(false);
    local_mesh_btn_->setEnabled(false);
    return;
  }

  mat_edit_->setEnabled(true);
  apply_btn_->setEnabled(true);
  local_min_->setEnabled(true);
  local_max_->setEnabled(true);
  local_mesh_btn_->setEnabled(true);

  if (selected_volumes.size() == 1) {
    const auto& v = selected_volumes.front();
    title_lbl_->setText("Properties — " + QString::fromStdString(v.name));
    id_lbl_->setText(QString("#%1").arg(v.id));
    mat_edit_->setText(QString::fromStdString(v.material));
    vol_lbl_->setText(QString::number(v.volume, 'g', 6));
    if (auto it = overrides.find(v.id); it != overrides.end()) {
      local_min_->setValue(it->second.min_size);
      local_max_->setValue(it->second.max_size);
    } else {
      local_min_->setValue(0.0);
      local_max_->setValue(0.0);
    }
    if (!v.bbox.empty()) {
      const Vec3 ext = v.bbox.hi - v.bbox.lo;
      bbox_lbl_->setText(QString("%1 × %2 × %3")
                             .arg(ext.x, 0, 'g', 4)
                             .arg(ext.y, 0, 'g', 4)
                             .arg(ext.z, 0, 'g', 4));
    } else {
      bbox_lbl_->setText("—");
    }
    surf_lbl_->setText(QString::number(adjacent_surfaces));
  } else {
    double total_vol = 0.0;
    for (const auto& v : selected_volumes) total_vol += v.volume;
    title_lbl_->setText(
        QString("Properties — %1 volumes selected").arg(selected_volumes.size()));
    id_lbl_->setText(QString("%1 items").arg(selected_volumes.size()));
    mat_edit_->clear();
    mat_edit_->setPlaceholderText("assign to all selected...");
    vol_lbl_->setText(QString::number(total_vol, 'g', 6) + " (sum)");
    bbox_lbl_->setText("—");
    surf_lbl_->setText(QString::number(adjacent_surfaces));
  }
}

}  // namespace cad2dagmc::gui
