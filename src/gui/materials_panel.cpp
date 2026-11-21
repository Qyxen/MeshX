// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/materials_panel.hpp"

#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPixmap>
#include <QStyle>
#include <QVBoxLayout>

#include <array>
#include <functional>
#include <map>

namespace cad2dagmc::gui {
namespace {

QColor swatch_for_material(const std::string& name) {
  if (name.empty()) return QColor("#9CA3AF");
  static constexpr std::array<const char*, 10> kHex = {{
      "#458AD1", "#DB853D", "#4FB375", "#C75C6B", "#9473CC",
      "#D1B847", "#3DB5BA", "#BD7AA8", "#75A657", "#6B87C2",
  }};
  return QColor(kHex[std::hash<std::string>{}(name) % kHex.size()]);
}

QIcon make_swatch_icon(const QColor& col) {
  QPixmap pm(12, 12);
  pm.fill(col);
  return QIcon(pm);
}

}  // namespace

MaterialsPanel::MaterialsPanel(QWidget* parent) : QWidget(parent) {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(6, 6, 6, 6);
  root->setSpacing(8);

  // Registered materials table
  mat_table_ = new QTableWidget(0, 3, this);
  mat_table_->setHorizontalHeaderLabels({"Material", "Vols", "DAGMC"});
  mat_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  mat_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  mat_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  mat_table_->verticalHeader()->setVisible(false);
  mat_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  mat_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  connect(mat_table_, &QTableWidget::cellClicked, this, [this](int row, int) {
    auto* item = mat_table_->item(row, 0);
    if (!item) return;
    const QString target = item->data(Qt::UserRole).toString();
    std::set<std::uint32_t> ids;
    for (const auto& v : cached_volumes_) {
      if (QString::fromStdString(v.material) == target) ids.insert(v.id);
    }
    emit select_volumes_requested(ids);
  });
  root->addWidget(mat_table_, 1);

  // Assign material box with live 27-char DAGMC validation
  auto* assign_box = new QGroupBox("Assign Material", this);
  auto* aform = new QFormLayout(assign_box);
  mat_name_edit_ = new QLineEdit("steel", assign_box);
  mat_valid_lbl_ = new QLabel("5 / 27 chars (valid)", assign_box);
  connect(mat_name_edit_, &QLineEdit::textChanged, this,
          &MaterialsPanel::update_name_validation);

  glob_edit_ = new QLineEdit(assign_box);
  glob_edit_->setPlaceholderText("e.g. fuel_*");
  auto* btn_row = new QHBoxLayout();
  auto* btn_sel = new QPushButton("To Selected", assign_box);
  auto* btn_glob = new QPushButton("By Glob", assign_box);
  btn_glob->setEnabled(false);
  btn_row->addWidget(btn_sel);
  btn_row->addWidget(btn_glob);

  auto update_glob_btn = [this, btn_glob] {
    const QString m = mat_name_edit_->text().trimmed();
    const QString g = glob_edit_->text().trimmed();
    const bool ok = !m.isEmpty() && m.toUtf8().size() <= 27 && !g.isEmpty();
    btn_glob->setEnabled(ok);
  };
  connect(glob_edit_, &QLineEdit::textChanged, this, update_glob_btn);
  connect(mat_name_edit_, &QLineEdit::textChanged, this, update_glob_btn);

  auto* btn_auto = new QPushButton("Auto-Assign from CAD Names", assign_box);
  connect(btn_sel, &QPushButton::clicked, this, [this] {
    const QString m = mat_name_edit_->text().trimmed();
    if (!m.isEmpty() && m.toUtf8().size() <= 27) {
      emit material_selected_volumes_requested(m);
    }
  });
  connect(btn_glob, &QPushButton::clicked, this, [this] {
    const QString m = mat_name_edit_->text().trimmed();
    const QString g = glob_edit_->text().trimmed();
    if (m.isEmpty() || g.isEmpty()) return;
    const auto ans = QMessageBox::question(
        this, "Confirm Bulk Material Assignment",
        QString("Assign material '%1' to all volumes matching '%2'?").arg(m, g));
    if (ans == QMessageBox::Yes) emit material_glob_requested(g, m);
  });
  connect(btn_auto, &QPushButton::clicked, this,
          &MaterialsPanel::auto_assign_cad_names_requested);

  aform->addRow("Name:", mat_name_edit_);
  aform->addRow("", mat_valid_lbl_);
  aform->addRow("Glob:", glob_edit_);
  aform->addRow(btn_row);
  aform->addRow(btn_auto);
  root->addWidget(assign_box);

  // Plane Boundary Condition selector
  auto* bc_box = new QGroupBox("Plane Boundary Condition", this);
  auto* bform = new QFormLayout(bc_box);
  bc_axis_ = new QComboBox(bc_box);
  bc_axis_->addItems({"X = const", "Y = const", "Z = const"});
  bc_offset_ = new QDoubleSpinBox(bc_box);
  bc_offset_->setDecimals(4);
  bc_offset_->setRange(-1e6, 1e6);
  bc_kind_ = new QComboBox(bc_box);
  bc_kind_->addItems({"reflecting", "vacuum", "white"});
  bc_tol_ = new QDoubleSpinBox(bc_box);
  bc_tol_->setDecimals(6);
  bc_tol_->setRange(1e-7, 10.0);
  bc_tol_->setValue(1e-4);
  auto* btn_bc = new QPushButton("Assign Plane BC", bc_box);
  connect(btn_bc, &QPushButton::clicked, this, [this] {
    emit assign_plane_bc_requested(bc_axis_->currentIndex(), bc_offset_->value(),
                                   bc_kind_->currentText(), bc_tol_->value());
  });
  bform->addRow("Plane:", bc_axis_);
  bform->addRow("Offset:", bc_offset_);
  bform->addRow("Kind:", bc_kind_);
  bform->addRow("Tol:", bc_tol_);
  bform->addRow(btn_bc);
  root->addWidget(bc_box);

  update_name_validation(mat_name_edit_->text());
}

void MaterialsPanel::update_name_validation(const QString& text) {
  const int len = text.trimmed().toUtf8().size();
  const char* role = "pass";
  if (len == 0) {
    mat_valid_lbl_->setText("Enter material name");
    role = "warn";
  } else if (len > 27) {
    mat_valid_lbl_->setText(QString("%1 / 27 chars (too long for DAGMC!)").arg(len));
    role = "error";
  } else {
    mat_valid_lbl_->setText(QString("%1 / 27 chars (valid)").arg(len));
    role = "pass";
  }
  mat_valid_lbl_->setProperty("role", role);
  mat_valid_lbl_->style()->unpolish(mat_valid_lbl_);
  mat_valid_lbl_->style()->polish(mat_valid_lbl_);
}

void MaterialsPanel::refresh(const std::vector<api::VolumeSummary>& volumes) {
  cached_volumes_ = volumes;
  std::map<std::string, int> counts;
  for (const auto& v : volumes) counts[v.material]++;

  mat_table_->setRowCount(static_cast<int>(counts.size()));
  int row = 0;
  for (const auto& [mat, count] : counts) {
    const QString label = mat.empty() ? "<unassigned>" : QString::fromStdString(mat);
    auto* name_item = new QTableWidgetItem(make_swatch_icon(swatch_for_material(mat)), label);
    name_item->setData(Qt::UserRole, QString::fromStdString(mat));
    auto* cnt_item = new QTableWidgetItem(QString::number(count));
    cnt_item->setTextAlignment(Qt::AlignCenter);

    QString status = "OK";
    QColor status_col("#059669");
    if (mat.empty()) {
      status = "Missing";
      status_col = QColor("#D97706");
    } else if (mat.size() > 27) {
      status = ">27ch";
      status_col = QColor("#DC2626");
    }
    auto* st_item = new QTableWidgetItem(status);
    st_item->setForeground(status_col);
    st_item->setTextAlignment(Qt::AlignCenter);

    mat_table_->setItem(row, 0, name_item);
    mat_table_->setItem(row, 1, cnt_item);
    mat_table_->setItem(row, 2, st_item);
    ++row;
  }
}

}  // namespace cad2dagmc::gui
