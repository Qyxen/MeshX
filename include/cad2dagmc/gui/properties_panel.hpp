// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QWidget>

#include <cstdint>
#include <map>
#include <vector>

#include "cad2dagmc/api/project.hpp"

namespace cad2dagmc::gui {

// Context-sensitive Properties Inspector shown when 1 or more volumes are selected.
class PropertiesPanel : public QWidget {
  Q_OBJECT
 public:
  explicit PropertiesPanel(QWidget* parent = nullptr);

  void set_selection(const std::vector<api::VolumeSummary>& selected_volumes,
                     std::size_t adjacent_surfaces,
                     const std::map<std::uint32_t, api::MeshSizeOverride>& overrides = {});
  void set_surface_selection(
      const api::SurfaceSummary& surf,
      const std::map<std::uint32_t, api::MeshSizeOverride>& surf_overrides = {});

 signals:
  void material_assign_requested(const std::vector<std::uint32_t>& volume_ids,
                                 const QString& material);
  void local_mesh_size_requested(const std::vector<std::uint32_t>& volume_ids,
                                 double min_size,
                                 double max_size);
  void surface_mesh_size_requested(std::uint32_t surface_id,
                                   double min_size,
                                   double max_size);

 private:
  std::vector<std::uint32_t> current_ids_;
  std::uint32_t current_surface_id_ = 0;
  QLabel* title_lbl_ = nullptr;
  QLabel* id_lbl_ = nullptr;
  QLabel* vol_lbl_ = nullptr;
  QLabel* bbox_lbl_ = nullptr;
  QLabel* surf_lbl_ = nullptr;
  QLineEdit* mat_edit_ = nullptr;
  QPushButton* apply_btn_ = nullptr;
  QDoubleSpinBox* local_min_ = nullptr;
  QDoubleSpinBox* local_max_ = nullptr;
  QPushButton* local_mesh_btn_ = nullptr;
};

}  // namespace cad2dagmc::gui
