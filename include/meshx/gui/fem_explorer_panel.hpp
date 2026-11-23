// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QTabWidget>
#include <QTreeWidget>
#include <QWidget>

#include <cstdint>
#include <set>

#include "meshx/gui/project_snapshot.hpp"

namespace meshx::gui {

// Left Explorer page for WorkbenchMode::Fem:
// Blocks | Sidesets & Nodesets | Entity Sizing Fields (Phase F5.3).
class FemExplorerPanel : public QWidget {
  Q_OBJECT
 public:
  explicit FemExplorerPanel(QWidget* parent = nullptr);

  void refresh(const ProjectSnapshot& snap,
               const std::set<std::uint32_t>& hidden_volumes);

  QTabWidget* tabs() const { return tabs_; }
  QTreeWidget* blocks_tree() const { return blocks_tree_; }
  QTreeWidget* sidesets_tree() const { return sidesets_tree_; }
  QTreeWidget* nodesets_tree() const { return nodesets_tree_; }

 signals:
  void volumes_selected(const std::set<std::uint32_t>& vol_ids);
  void volume_visibility_toggled(std::uint32_t vol_id, bool visible);
  void block_assign_requested(std::uint32_t block_id, const QString& block_name);
  void sideset_from_surfaces_requested(const QString& name, const QString& bc_type);
  void sideset_from_plane_requested(int axis,
                                    double offset,
                                    const QString& name,
                                    const QString& bc_type);
  void nodeset_from_surfaces_requested(const QString& name);
  void clear_fem_sets_requested();
  void sizing_field_requested(const QString& target_kind,
                              std::uint32_t entity_id,
                              double min_size,
                              double max_size);
  void clear_sizing_fields_requested();

 private:
  QTabWidget* tabs_ = nullptr;
  QTreeWidget* blocks_tree_ = nullptr;
  QSpinBox* block_id_sb_ = nullptr;
  QLineEdit* block_name_ed_ = nullptr;

  QTreeWidget* sidesets_tree_ = nullptr;
  QTreeWidget* nodesets_tree_ = nullptr;
  QLineEdit* ss_name_ed_ = nullptr;
  QComboBox* ss_bc_cb_ = nullptr;
  QComboBox* plane_axis_cb_ = nullptr;
  QDoubleSpinBox* plane_off_sb_ = nullptr;

  QTreeWidget* fields_tree_ = nullptr;
  QComboBox* field_kind_cb_ = nullptr;
  QSpinBox* field_id_sb_ = nullptr;
  QDoubleSpinBox* field_min_sb_ = nullptr;
  QDoubleSpinBox* field_max_sb_ = nullptr;
};

}  // namespace meshx::gui
