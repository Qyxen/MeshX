// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/fem_pipeline_panel.hpp"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QVBoxLayout>

namespace meshx::gui {

FemPipelinePanel::FemPipelinePanel(QWidget* parent) : QWidget(parent) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);

  auto* scroll = new QScrollArea(this);
  scroll->setWidgetResizable(true);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

  auto* panel = new QWidget(scroll);
  auto* lay = new QVBoxLayout(panel);
  lay->setSizeConstraint(QLayout::SetMinimumSize);
  lay->setContentsMargins(5, 6, 5, 6);
  lay->setSpacing(6);

  // 1. Import
  cards_[0] = new CollapsibleCard("1.", "Import CAD / Exodus", false, panel);
  auto* btn_imp = new QPushButton("Import CAD or .exo...", cards_[0]);
  connect(btn_imp, &QPushButton::clicked, this, &FemPipelinePanel::import_requested);
  cards_[0]->body_layout()->addWidget(btn_imp);
  lay->addWidget(cards_[0]);

  // 2. Heal
  cards_[1] = new CollapsibleCard("2.", "Heal Geometry", true, panel);
  auto* heal_form = new QFormLayout();
  heal_tol_sb_ = new QDoubleSpinBox(cards_[1]);
  heal_tol_sb_->setDecimals(7);
  heal_tol_sb_->setRange(1e-9, 1.0);
  heal_tol_sb_->setValue(1e-6);
  heal_form->addRow("Tolerance:", heal_tol_sb_);
  auto* btn_heal = new QPushButton("Heal Geometry", cards_[1]);
  connect(btn_heal, &QPushButton::clicked, this, [this] { emit heal_requested(heal_tol_sb_->value()); });
  cards_[1]->body_layout()->addLayout(heal_form);
  cards_[1]->body_layout()->addWidget(btn_heal);
  lay->addWidget(cards_[1]);

  // 3. Imprint & Interfaces
  cards_[2] = new CollapsibleCard("3.", "Imprint && Interfaces", true, panel);
  auto* imp_form = new QFormLayout();
  overlap_cb_ = new QComboBox(cards_[2]);
  overlap_cb_->addItems({"error", "ignore", "priority", "split"});
  interface_cb_ = new QComboBox(cards_[2]);
  interface_cb_->addItem("Conformal (Shared Nodes)", "conformal");
  interface_cb_->addItem("Split Contact Pairs", "split_contact");
  imp_form->addRow("Overlaps:", overlap_cb_);
  imp_form->addRow("Interfaces:", interface_cb_);
  auto* btn_imprint = new QPushButton("Imprint && Merge", cards_[2]);
  connect(btn_imprint, &QPushButton::clicked, this, [this] {
    emit imprint_requested(overlap_cb_->currentText(), interface_cb_->currentData().toString());
  });
  cards_[2]->body_layout()->addLayout(imp_form);
  cards_[2]->body_layout()->addWidget(btn_imprint);
  lay->addWidget(cards_[2]);

  // 4. Blocks, Sidesets & Nodesets
  cards_[3] = new CollapsibleCard("4.", "Blocks, Sidesets && Nodesets", true, panel);
  auto* sets_hint = new QLabel("Configure blocks, sidesets & sizing fields in Explorer.", cards_[3]);
  sets_hint->setWordWrap(true);
  auto* btn_sync = new QPushButton("Sync Sets from CAD/BCs", cards_[3]);
  connect(btn_sync, &QPushButton::clicked, this, &FemPipelinePanel::sync_sets_requested);
  cards_[3]->body_layout()->addWidget(sets_hint);
  cards_[3]->body_layout()->addWidget(btn_sync);
  lay->addWidget(cards_[3]);

  // 5. 3D Volume Meshing
  cards_[4] = new CollapsibleCard("5.", "3D Volume Meshing", false, panel);
  auto* mform = new QFormLayout();
  order_cb_ = new QComboBox(cards_[4]);
  order_cb_->addItem("Linear TET4 (Order 1)", 1);
  order_cb_->addItem("Quadratic TET10 (Order 2)", 2);
  mesher_cb_ = new QComboBox(cards_[4]);
  mesher_cb_->addItem("Gmsh 3D (HXT / Delaunay)", "gmsh");
  mesher_cb_->addItem("OCCT Surface Only", "occt");
  min_size_sb_ = new QDoubleSpinBox(cards_[4]);
  min_size_sb_->setDecimals(5);
  min_size_sb_->setRange(0.0, 1e5);
  max_size_sb_ = new QDoubleSpinBox(cards_[4]);
  max_size_sb_->setDecimals(5);
  max_size_sb_->setRange(0.0, 1e5);
  curvature_cb_ = new QCheckBox("Curvature-adaptive sizing", cards_[4]);
  curvature_cb_->setChecked(true);
  gradation_sb_ = new QDoubleSpinBox(cards_[4]);
  gradation_sb_->setRange(0.0, 1.0);
  gradation_sb_->setSingleStep(0.1);
  gradation_sb_->setValue(1.0);
  optimize_cb_ = new QCheckBox("Optimize + Netgen smooth", cards_[4]);
  optimize_cb_->setChecked(true);

  mform->addRow("Element Order:", order_cb_);
  mform->addRow("Mesher:", mesher_cb_);
  mform->addRow("Min Size (0=auto):", min_size_sb_);
  mform->addRow("Max Size (0=auto):", max_size_sb_);
  mform->addRow("Boundary Extend:", gradation_sb_);
  auto* btn_mesh = new QPushButton("Generate 3D FEM Mesh", cards_[4]);
  btn_mesh->setProperty("primary", true);
  connect(btn_mesh, &QPushButton::clicked, this, &FemPipelinePanel::mesh_requested);
  cards_[4]->body_layout()->addLayout(mform);
  cards_[4]->body_layout()->addWidget(curvature_cb_);
  cards_[4]->body_layout()->addWidget(optimize_cb_);
  cards_[4]->body_layout()->addWidget(btn_mesh);
  lay->addWidget(cards_[4]);

  // 6. Element Quality Audit & Auto-Refine
  cards_[5] = new CollapsibleCard("6.", "Quality Audit && Auto-Refine", false, panel);
  auto* qform = new QFormLayout();
  min_sj_sb_ = new QDoubleSpinBox(cards_[5]);
  min_sj_sb_->setRange(0.01, 0.90);
  min_sj_sb_->setSingleStep(0.05);
  min_sj_sb_->setValue(0.15);
  max_iters_sb_ = new QSpinBox(cards_[5]);
  max_iters_sb_->setRange(1, 10);
  max_iters_sb_->setValue(4);
  qform->addRow("Min Jacobian:", min_sj_sb_);
  qform->addRow("Max Iters:", max_iters_sb_);

  auto* qbtns = new QHBoxLayout();
  auto* btn_check = new QPushButton("Check Quality", cards_[5]);
  auto* btn_refine = new QPushButton("Auto-Refine", cards_[5]);
  connect(btn_check, &QPushButton::clicked, this, &FemPipelinePanel::verify_requested);
  connect(btn_refine, &QPushButton::clicked, this, &FemPipelinePanel::auto_refine_requested);
  qbtns->addWidget(btn_check);
  qbtns->addWidget(btn_refine);

  quality_lbl_ = new QLabel("Not yet audited.", cards_[5]);
  quality_lbl_->setWordWrap(true);
  btn_zoom_worst_ = new QPushButton("Zoom to Worst Tet", cards_[5]);
  btn_zoom_worst_->setEnabled(false);
  connect(btn_zoom_worst_, &QPushButton::clicked, this, [this] {
    if (has_worst_) emit zoom_worst_requested(worst_pt_);
  });

  cards_[5]->body_layout()->addLayout(qform);
  cards_[5]->body_layout()->addLayout(qbtns);
  cards_[5]->body_layout()->addWidget(quality_lbl_);
  cards_[5]->body_layout()->addWidget(btn_zoom_worst_);
  lay->addWidget(cards_[5]);

  // 7. Export (.exo / .msh / .vtu)
  cards_[6] = new CollapsibleCard("7.", "Export Exodus II && FEM", false, panel);
  auto* btn_exo = new QPushButton("Export Exodus (.exo)", cards_[6]);
  btn_exo->setProperty("primary", true);
  connect(btn_exo, &QPushButton::clicked, this, &FemPipelinePanel::export_exodus_requested);
  auto* row_ex = new QHBoxLayout();
  auto* btn_vtu = new QPushButton("Export .vtu", cards_[6]);
  auto* btn_msh = new QPushButton("Export .msh", cards_[6]);
  connect(btn_vtu, &QPushButton::clicked, this, &FemPipelinePanel::export_vtu_requested);
  connect(btn_msh, &QPushButton::clicked, this, &FemPipelinePanel::export_msh_requested);
  row_ex->addWidget(btn_vtu);
  row_ex->addWidget(btn_msh);
  cards_[6]->body_layout()->addWidget(btn_exo);
  cards_[6]->body_layout()->addLayout(row_ex);
  lay->addWidget(cards_[6]);

  lay->addStretch();
  scroll->setWidget(panel);
  outer->addWidget(scroll);
}

api::FemMeshSpec FemPipelinePanel::current_mesh_spec() const {
  api::FemMeshSpec s;
  s.element_order = order_cb_->currentData().toInt();
  s.mesher = mesher_cb_->currentData().toString().toStdString();
  s.min_mesh_size = min_size_sb_->value();
  s.max_mesh_size = max_size_sb_->value();
  s.curvature_sizing = curvature_cb_->isChecked();
  s.size_gradation = gradation_sb_->value();
  s.optimize_mesh = optimize_cb_->isChecked();
  s.interface_mode = interface_cb_->currentData().toString().toStdString();
  return s;
}

api::FemAutoRefineSpec FemPipelinePanel::current_refine_spec() const {
  api::FemAutoRefineSpec a;
  a.mesh = current_mesh_spec();
  a.max_iters = max_iters_sb_->value();
  a.min_scaled_jacobian = min_sj_sb_->value();
  return a;
}

double FemPipelinePanel::heal_tolerance() const { return heal_tol_sb_->value(); }
std::string FemPipelinePanel::overlap_policy() const { return overlap_cb_->currentText().toStdString(); }
std::string FemPipelinePanel::interface_mode() const { return interface_cb_->currentData().toString().toStdString(); }

void FemPipelinePanel::set_quality_summary(const api::FemQualitySummary& s,
                                           bool has_worst,
                                           Vec3 worst_centroid) {
  has_worst_ = has_worst;
  worst_pt_ = worst_centroid;
  btn_zoom_worst_->setEnabled(has_worst);
  quality_lbl_->setText(
      QString("Status: %1 | Order: TET%2\nBlocks: %3 | Tets: %4\n"
              "Scaled Jacobian min/avg: %5 / %6\nMax Aspect Ratio: %7 | Min Dihedral: %8 deg\n"
              "Inverted: %9 | Poor: %10 | Boundary Mismatches: %11")
          .arg(s.passed ? "PASSED" : "FAILED")
          .arg(s.elem_order == 2 ? 10 : 4)
          .arg(s.total_blocks)
          .arg(s.total_tets)
          .arg(s.min_scaled_jacobian, 0, 'f', 3)
          .arg(s.avg_scaled_jacobian, 0, 'f', 3)
          .arg(s.max_aspect_ratio, 0, 'f', 2)
          .arg(s.min_dihedral_deg, 0, 'f', 1)
          .arg(s.inverted_tets)
          .arg(s.poor_tets)
          .arg(s.boundary_mismatches));
}

}  // namespace meshx::gui
