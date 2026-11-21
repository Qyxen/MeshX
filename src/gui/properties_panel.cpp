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
}

void PropertiesPanel::set_selection(
    const std::vector<api::VolumeSummary>& selected_volumes,
    std::size_t adjacent_surfaces) {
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
    return;
  }

  mat_edit_->setEnabled(true);
  apply_btn_->setEnabled(true);

  if (selected_volumes.size() == 1) {
    const auto& v = selected_volumes.front();
    title_lbl_->setText("Properties — " + QString::fromStdString(v.name));
    id_lbl_->setText(QString("#%1").arg(v.id));
    mat_edit_->setText(QString::fromStdString(v.material));
    vol_lbl_->setText(QString::number(v.volume, 'g', 6));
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
