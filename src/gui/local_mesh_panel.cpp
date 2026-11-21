// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/local_mesh_panel.hpp"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace cad2dagmc::gui {

LocalMeshPanel::LocalMeshPanel(QWidget* parent) : QWidget(parent) {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 4, 0, 0);
  root->setSpacing(4);

  auto* grid = new QGridLayout();
  grid->setContentsMargins(0, 0, 0, 0);
  grid->setSpacing(4);

  target_combo_ = new QComboBox(this);
  target_combo_->addItems({"Volume", "Surface"});

  id_spin_ = new QSpinBox(this);
  id_spin_->setRange(1, 1000000);
  id_spin_->setPrefix("#");

  min_spin_ = new QDoubleSpinBox(this);
  min_spin_->setDecimals(4);
  min_spin_->setRange(0.0, 1e5);
  min_spin_->setPrefix("min:");

  max_spin_ = new QDoubleSpinBox(this);
  max_spin_->setDecimals(4);
  max_spin_->setRange(0.0, 1e5);
  max_spin_->setPrefix("max:");

  grid->addWidget(target_combo_, 0, 0);
  grid->addWidget(id_spin_, 0, 1);
  grid->addWidget(min_spin_, 1, 0);
  grid->addWidget(max_spin_, 1, 1);
  root->addLayout(grid);

  auto* btn_row = new QHBoxLayout();
  btn_row->setContentsMargins(0, 0, 0, 0);
  btn_row->setSpacing(4);
  auto* btn_add = new QPushButton("Set Local Size", this);
  auto* btn_rm = new QPushButton("Remove", this);
  auto* btn_clr = new QPushButton("Clear", this);
  btn_row->addWidget(btn_add, 1);
  btn_row->addWidget(btn_rm);
  btn_row->addWidget(btn_clr);
  root->addLayout(btn_row);

  list_ = new QListWidget(this);
  list_->setMaximumHeight(84);
  list_->setToolTip("Active local mesh size overrides (Volume or Surface)");
  root->addWidget(list_);

  connect(btn_add, &QPushButton::clicked, this, [this] {
    emit override_set_requested(target_combo_->currentIndex() == 1,
                                static_cast<std::uint32_t>(id_spin_->value()),
                                min_spin_->value(), max_spin_->value());
  });
  connect(btn_rm, &QPushButton::clicked, this, [this] {
    auto* item = list_->currentItem();
    if (!item) return;
    const bool is_surf = item->data(Qt::UserRole).toBool();
    const std::uint32_t id = item->data(Qt::UserRole + 1).toUInt();
    emit override_set_requested(is_surf, id, 0.0, 0.0);
  });
  connect(btn_clr, &QPushButton::clicked, this, &LocalMeshPanel::override_clear_requested);
}

void LocalMeshPanel::refresh(
    const std::map<std::uint32_t, api::MeshSizeOverride>& vol_overrides,
    const std::map<std::uint32_t, api::MeshSizeOverride>& surf_overrides) {
  list_->clear();
  for (const auto& [vid, ov] : vol_overrides) {
    auto* item = new QListWidgetItem(
        QString("Vol #%1  [min=%2, max=%3]").arg(vid).arg(ov.min_size).arg(ov.max_size));
    item->setData(Qt::UserRole, false);
    item->setData(Qt::UserRole + 1, vid);
    list_->addItem(item);
  }
  for (const auto& [sid, ov] : surf_overrides) {
    auto* item = new QListWidgetItem(
        QString("Surf #%1  [min=%2, max=%3]").arg(sid).arg(ov.min_size).arg(ov.max_size));
    item->setData(Qt::UserRole, true);
    item->setData(Qt::UserRole + 1, sid);
    list_->addItem(item);
  }
}

}  // namespace cad2dagmc::gui
