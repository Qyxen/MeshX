// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QWidget>

#include <array>

#include "meshx/api/project.hpp"
#include "meshx/gui/collapsible_card.hpp"

namespace meshx::gui {

// Right Pipeline & Quality Inspector page for WorkbenchMode::Fem (Phase F5.4).
class FemPipelinePanel : public QWidget {
  Q_OBJECT
 public:
  explicit FemPipelinePanel(QWidget* parent = nullptr);

  api::FemMeshSpec current_mesh_spec() const;
  api::FemAutoRefineSpec current_refine_spec() const;
  double heal_tolerance() const;
  std::string overlap_policy() const;
  std::string interface_mode() const;
  void set_quality_summary(const api::FemQualitySummary& summary,
                           bool has_worst,
                           Vec3 worst_centroid);

 signals:
  void import_requested();
  void heal_requested(double tol);
  void imprint_requested(const QString& overlap_policy, const QString& iface_mode);
  void sync_sets_requested();
  void mesh_requested();
  void auto_refine_requested();
  void verify_requested();
  void export_exodus_requested();
  void export_vtu_requested();
  void export_msh_requested();
  void zoom_worst_requested(Vec3 point);

 private:
  std::array<CollapsibleCard*, 7> cards_{};
  QDoubleSpinBox* heal_tol_sb_ = nullptr;
  QComboBox* overlap_cb_ = nullptr;
  QComboBox* interface_cb_ = nullptr;

  QComboBox* order_cb_ = nullptr;
  QComboBox* mesher_cb_ = nullptr;
  QDoubleSpinBox* min_size_sb_ = nullptr;
  QDoubleSpinBox* max_size_sb_ = nullptr;
  QCheckBox* curvature_cb_ = nullptr;
  QDoubleSpinBox* gradation_sb_ = nullptr;
  QCheckBox* optimize_cb_ = nullptr;

  QDoubleSpinBox* min_sj_sb_ = nullptr;
  QSpinBox* max_iters_sb_ = nullptr;
  QLabel* quality_lbl_ = nullptr;
  QPushButton* btn_zoom_worst_ = nullptr;
  bool has_worst_ = false;
  Vec3 worst_pt_{};
};

}  // namespace meshx::gui
