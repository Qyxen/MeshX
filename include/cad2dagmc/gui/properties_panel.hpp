// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QWidget>

#include <cstdint>
#include <map>
#include <vector>

#include "cad2dagmc/api/project.hpp"
#include "cad2dagmc/gui/project_snapshot.hpp"

namespace cad2dagmc::gui {

// Stacked Context Inspector (GUI-3.5 / L4, L8, I7):
// Page 0: Project Summary (no selection)
// Page 1: Single Volume (editable name, material combo + 27-char validation, faceting override)
// Page 2: Multi-Volume (count, total volume, bulk material combo, bulk faceting override)
// Page 3: Surface (ID, area, BC combo, Fwd/Rev volume jump links, faceting override)
class PropertiesPanel : public QWidget {
  Q_OBJECT
 public:
  explicit PropertiesPanel(QWidget* parent = nullptr);

  void set_project_summary(const ProjectSnapshot& snap);
  void set_known_materials(const QStringList& materials);
  void set_selection(const std::vector<api::VolumeSummary>& selected_volumes,
                     std::size_t adjacent_surfaces,
                     const std::map<std::uint32_t, api::MeshSizeOverride>& overrides = {});
  void set_surface_selection(
      const api::SurfaceSummary& surf,
      const std::map<std::uint32_t, api::MeshSizeOverride>& surf_overrides = {});

  int current_page_index() const { return stack_ ? stack_->currentIndex() : 0; }

 signals:
  void volume_rename_requested(std::uint32_t volume_id, const QString& new_name);
  void material_assign_requested(const std::vector<std::uint32_t>& volume_ids,
                                 const QString& material);
  void surface_bc_assign_requested(std::uint32_t surface_id, const QString& bc);
  void jump_to_volume_requested(std::uint32_t volume_id);
  void local_mesh_size_requested(const std::vector<std::uint32_t>& volume_ids,
                                 double min_size,
                                 double max_size);
  void surface_mesh_size_requested(std::uint32_t surface_id,
                                   double min_size,
                                   double max_size);

 private:
  QStackedWidget* stack_ = nullptr;
  QLabel* title_lbl_ = nullptr;

  // Page 0: Project Summary
  QLabel* sum_vols_lbl_ = nullptr;
  QLabel* sum_surfs_lbl_ = nullptr;
  QLabel* sum_tris_lbl_ = nullptr;
  QLabel* sum_unassigned_lbl_ = nullptr;
  QLabel* sum_overrides_lbl_ = nullptr;

  // Page 1: Single Volume
  QLabel* v1_id_lbl_ = nullptr;
  QLineEdit* v1_name_edit_ = nullptr;
  QComboBox* v1_mat_combo_ = nullptr;
  QLabel* v1_mat_valid_ = nullptr;
  QLabel* v1_vol_lbl_ = nullptr;
  QLabel* v1_bbox_lbl_ = nullptr;
  QLabel* v1_surfs_lbl_ = nullptr;
  QDoubleSpinBox* v1_min_sb_ = nullptr;
  QDoubleSpinBox* v1_max_sb_ = nullptr;

  // Page 2: Multi-Volume
  QLabel* vm_count_lbl_ = nullptr;
  QLabel* vm_vol_lbl_ = nullptr;
  QLabel* vm_surfs_lbl_ = nullptr;
  QComboBox* vm_mat_combo_ = nullptr;
  QDoubleSpinBox* vm_min_sb_ = nullptr;
  QDoubleSpinBox* vm_max_sb_ = nullptr;

  // Page 3: Surface
  QLabel* sf_id_lbl_ = nullptr;
  QLabel* sf_area_lbl_ = nullptr;
  QComboBox* sf_bc_combo_ = nullptr;
  QPushButton* sf_fwd_btn_ = nullptr;
  QPushButton* sf_rev_btn_ = nullptr;
  QDoubleSpinBox* sf_min_sb_ = nullptr;
  QDoubleSpinBox* sf_max_sb_ = nullptr;

  std::vector<std::uint32_t> current_ids_;
  std::uint32_t current_surface_id_ = 0;
  std::uint32_t current_fwd_vol_ = 0;
  std::uint32_t current_rev_vol_ = 0;
};

}  // namespace cad2dagmc::gui
