// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

#include <cstdint>
#include <set>
#include <vector>

#include "cad2dagmc/api/project.hpp"

namespace cad2dagmc::gui {

// Tabbed Materials & Boundary Conditions authoring panel for the left dock.
class MaterialsPanel : public QWidget {
  Q_OBJECT
 public:
  explicit MaterialsPanel(QWidget* parent = nullptr);

  void refresh(const std::vector<api::VolumeSummary>& volumes);

 signals:
  void material_selected_volumes_requested(const QString& material);
  void material_glob_requested(const QString& glob, const QString& material);
  void auto_assign_cad_names_requested();
  void select_volumes_requested(const std::set<std::uint32_t>& volume_ids);
  void assign_plane_bc_requested(int axis, double offset, const QString& kind, double tol);

 private:
  void update_name_validation(const QString& text);

  std::vector<api::VolumeSummary> cached_volumes_;
  QTableWidget* mat_table_ = nullptr;
  QLineEdit* mat_name_edit_ = nullptr;
  QLabel* mat_valid_lbl_ = nullptr;
  QLineEdit* glob_edit_ = nullptr;
  QComboBox* bc_axis_ = nullptr;
  QDoubleSpinBox* bc_offset_ = nullptr;
  QComboBox* bc_kind_ = nullptr;
  QDoubleSpinBox* bc_tol_ = nullptr;
};

}  // namespace cad2dagmc::gui
