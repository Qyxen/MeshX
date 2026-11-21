// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "cad2dagmc/api/project.hpp"

namespace cad2dagmc::gui {

// Auto-Assign Rules dialog with live preview table & conflict highlighting (GUI-3.7).
class AutoAssignRulesDialog : public QDialog {
  Q_OBJECT
 public:
  explicit AutoAssignRulesDialog(const std::vector<api::VolumeSummary>& volumes,
                                 QWidget* parent = nullptr);

  // Returns map of volume_id -> proposed material name.
  std::map<std::uint32_t, std::string> proposed_assignments() const { return proposed_; }

 private:
  void rebuild_preview();

  std::vector<api::VolumeSummary> volumes_;
  std::map<std::uint32_t, std::string> proposed_;
  QTableWidget* rules_table_ = nullptr;
  QTableWidget* preview_table_ = nullptr;
};

// Materials Registry & Plane-BC Authoring Panel (GUI-3.6 & GUI-3.9).
class MaterialsPanel : public QWidget {
  Q_OBJECT
 public:
  explicit MaterialsPanel(QWidget* parent = nullptr);

  void refresh(const std::vector<api::VolumeSummary>& volumes);
  const std::map<std::string, QColor>& material_colors() const { return custom_colors_; }
  void set_plane_offset_from_point(int axis, double coord);

 signals:
  void material_selected_volumes_requested(const QString& material);
  void material_glob_requested(const QString& glob, const QString& material);
  void auto_assign_cad_names_requested();
  void auto_assign_rules_applied(const std::map<std::uint32_t, std::string>& assignments);
  void material_color_changed(const QString& material, const QColor& color);
  void select_volumes_requested(const std::set<std::uint32_t>& volume_ids);
  void assign_plane_bc_requested(int axis, double offset, const QString& kind, double tol);
  void pick_planar_face_requested(int axis, const QString& kind, double tol);

 private:
  void update_name_validation(const QString& text);
  void open_rules_dialog();

  std::vector<api::VolumeSummary> cached_volumes_;
  std::map<std::string, QColor> custom_colors_;
  std::map<std::string, QString> material_notes_;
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
