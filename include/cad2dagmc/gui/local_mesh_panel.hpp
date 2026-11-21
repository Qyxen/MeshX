// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QListWidget>
#include <QSpinBox>
#include <QWidget>

#include <cstdint>
#include <map>

#include "cad2dagmc/api/project.hpp"

namespace cad2dagmc::gui {

// Compact GUI widget to add, view, and remove local per-Volume and per-Surface
// min/max mesh size overrides by entity ID.
class LocalMeshPanel : public QWidget {
  Q_OBJECT
 public:
  explicit LocalMeshPanel(QWidget* parent = nullptr);

  void refresh(const std::map<std::uint32_t, api::MeshSizeOverride>& vol_overrides,
               const std::map<std::uint32_t, api::MeshSizeOverride>& surf_overrides);

 signals:
  void override_set_requested(bool is_surface, std::uint32_t entity_id,
                              double min_size, double max_size);
  void override_clear_requested();

 private:
  QComboBox* target_combo_ = nullptr;
  QSpinBox* id_spin_ = nullptr;
  QDoubleSpinBox* min_spin_ = nullptr;
  QDoubleSpinBox* max_spin_ = nullptr;
  QListWidget* list_ = nullptr;
};

}  // namespace cad2dagmc::gui
