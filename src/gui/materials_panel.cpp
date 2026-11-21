// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/materials_panel.hpp"

#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPixmap>
#include <QRegularExpression>
#include <QStyle>
#include <QVBoxLayout>

#include <functional>

#include "cad2dagmc/gui/design_tokens.hpp"
#include "cad2dagmc/gui/ui_components.hpp"

namespace cad2dagmc::gui {
namespace {

bool glob_match_name(const QString& pat, const QString& str) {
  const QString rx = QRegularExpression::wildcardToRegularExpression(pat);
  return QRegularExpression(rx, QRegularExpression::CaseInsensitiveOption)
      .match(str)
      .hasMatch();
}

QColor swatch_for_material(const std::string& name,
                           const std::map<std::string, QColor>& custom) {
  if (name.empty()) return QColor(active_tokens().text_muted);
  if (auto it = custom.find(name); it != custom.end()) return it->second;
  return material_swatch_color(std::hash<std::string>{}(name));
}

QIcon make_swatch_icon(const QColor& col) {
  QPixmap pm(12, 12);
  pm.fill(col);
  return QIcon(pm);
}

}  // namespace

AutoAssignRulesDialog::AutoAssignRulesDialog(
    const std::vector<api::VolumeSummary>& volumes, QWidget* parent)
    : QDialog(parent), volumes_(volumes) {
  setWindowTitle("Auto-Assign Material Rules (Preview & Conflict Check)");
  center_compact_dialog(*this, parent, 580, 410);
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(8, 8, 8, 8);
  root->setSpacing(6);

  auto* rules_box = new QGroupBox(
      "Ordered Glob Rules (applied after CAD 'mat:<name>' / '_mat_<name>' prefix extraction)",
      this);
  auto* rlay = new QVBoxLayout(rules_box);
  rlay->setContentsMargins(8, 8, 8, 8);
  rlay->setSpacing(6);
  rules_table_ = new QTableWidget(4, 2, rules_box);
  rules_table_->setHorizontalHeaderLabels({"Volume Name Glob", "Material Tag (<=27 chars)"});
  rules_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  rules_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  const std::pair<const char*, const char*> kDefaults[4] = {
      {"*fuel*", "uo2"}, {"*clad*", "zircaloy"}, {"*cool* / *water*", "water"}, {"*vessel* / *shield*", "steel"}};
  const char* kGlobs[4] = {"*fuel*", "*clad*", "*water*", "*shield*"};
  for (int i = 0; i < 4; ++i) {
    rules_table_->setItem(i, 0, new QTableWidgetItem(kGlobs[i]));
    rules_table_->setItem(i, 1, new QTableWidgetItem(kDefaults[i].second));
  }
  connect(rules_table_, &QTableWidget::cellChanged, this, [this](int, int) { rebuild_preview(); });

  auto* rbtn_row = new QHBoxLayout();
  auto* add_btn = new QPushButton("+ Add Rule", rules_box);
  connect(add_btn, &QPushButton::clicked, this, [this] {
    const int r = rules_table_->rowCount();
    rules_table_->insertRow(r);
    rules_table_->setItem(r, 0, new QTableWidgetItem("*"));
    rules_table_->setItem(r, 1, new QTableWidgetItem("steel"));
  });
  rbtn_row->addWidget(add_btn);
  rbtn_row->addStretch();
  rlay->addWidget(rules_table_);
  rlay->addLayout(rbtn_row);
  root->addWidget(rules_box);

  auto* prev_box = new QGroupBox("Assignment Preview (Conflicts highlighted)", this);
  auto* play = new QVBoxLayout(prev_box);
  play->setContentsMargins(8, 8, 8, 8);
  play->setSpacing(6);
  preview_table_ = new QTableWidget(0, 4, prev_box);
  preview_table_->setHorizontalHeaderLabels({"Vol ID", "Name", "Current", "Proposed (Rule)"});
  preview_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  preview_table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
  preview_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  play->addWidget(preview_table_);
  root->addWidget(prev_box, 1);

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, this);
  if (auto* apply_btn = buttons->button(QDialogButtonBox::Apply)) {
    apply_btn->setProperty("primary", true);
    apply_btn->style()->unpolish(apply_btn);
    apply_btn->style()->polish(apply_btn);
  }
  connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  root->addWidget(buttons);

  rebuild_preview();
}

void AutoAssignRulesDialog::rebuild_preview() {
  proposed_.clear();
  preview_table_->setRowCount(static_cast<int>(volumes_.size()));
  const Tokens& tok = active_tokens();

  for (int i = 0; i < static_cast<int>(volumes_.size()); ++i) {
    const auto& v = volumes_[static_cast<std::size_t>(i)];
    const QString vname = QString::fromStdString(v.name);
    QString prop;
    QString source;
    int matches = 0;

    // 1. CAD name convention: mat:<name> or <part>_mat_<name>
    if (vname.startsWith("mat:", Qt::CaseInsensitive)) {
      prop = vname.mid(4).trimmed();
      source = "CAD mat:*";
      ++matches;
    } else if (int idx = vname.indexOf("_mat_", 0, Qt::CaseInsensitive); idx >= 0) {
      prop = vname.mid(idx + 5).trimmed();
      source = "CAD _mat_*";
      ++matches;
    }

    // 2. Glob rules
    for (int r = 0; r < rules_table_->rowCount(); ++r) {
      auto* gi = rules_table_->item(r, 0);
      auto* mi = rules_table_->item(r, 1);
      if (!gi || !mi) continue;
      const QString g = gi->text().trimmed();
      const QString m = mi->text().trimmed();
      if (g.isEmpty() || m.isEmpty()) continue;
      if (glob_match_name(g, vname)) {
        if (prop.isEmpty()) {
          prop = m;
          source = QString("Rule #%1 (%2)").arg(r + 1).arg(g);
        }
        ++matches;
      }
    }

    if (!prop.isEmpty()) proposed_[v.id] = prop.toStdString();

    preview_table_->setItem(i, 0, new QTableWidgetItem(QString("#%1").arg(v.id)));
    preview_table_->setItem(i, 1, new QTableWidgetItem(vname));
    preview_table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(v.material)));
    const QString label = prop.isEmpty()
                              ? "<no match>"
                              : QString("%1  [%2]%3")
                                    .arg(prop, source, matches > 1 ? " (CONFLICT)" : "");
    auto* pi = new QTableWidgetItem(label);
    if (matches > 1) pi->setForeground(QColor(tok.status_warn));
    else if (!prop.isEmpty()) pi->setForeground(QColor(tok.status_pass));
    preview_table_->setItem(i, 3, pi);
  }
}

MaterialsPanel::MaterialsPanel(QWidget* parent) : QWidget(parent) {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(6, 6, 6, 6);
  root->setSpacing(8);

  // Registered materials table (double-click col 0 to pick custom swatch color, col 3 to edit notes)
  mat_table_ = new QTableWidget(0, 4, this);
  mat_table_->setHorizontalHeaderLabels({"Material", "Vols", "DAGMC", "Notes"});
  mat_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  mat_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  mat_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  mat_table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
  mat_table_->verticalHeader()->setVisible(false);
  mat_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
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
  connect(mat_table_, &QTableWidget::cellDoubleClicked, this, [this](int row, int col) {
    if (col != 0) return;
    auto* item = mat_table_->item(row, 0);
    if (!item) return;
    const QString mat = item->data(Qt::UserRole).toString();
    if (mat.isEmpty()) return;
    const QColor initial = swatch_for_material(mat.toStdString(), custom_colors_);
    const QColor picked = QColorDialog::getColor(initial, this, "Material Color — " + mat);
    if (picked.isValid()) {
      custom_colors_[mat.toStdString()] = picked;
      item->setIcon(make_swatch_icon(picked));
      emit material_color_changed(mat, picked);
    }
  });
  connect(mat_table_, &QTableWidget::cellChanged, this, [this](int row, int col) {
    if (col != 3) return;
    auto* m_item = mat_table_->item(row, 0);
    auto* n_item = mat_table_->item(row, 3);
    if (m_item && n_item) {
      material_notes_[m_item->data(Qt::UserRole).toString().toStdString()] = n_item->text();
    }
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
    btn_glob->setEnabled(!m.isEmpty() && m.toUtf8().size() <= 27 && !g.isEmpty());
  };
  connect(glob_edit_, &QLineEdit::textChanged, this, update_glob_btn);
  connect(mat_name_edit_, &QLineEdit::textChanged, this, update_glob_btn);

  auto* auto_row = new QHBoxLayout();
  auto* btn_auto = new QPushButton("From CAD Names", assign_box);
  auto* btn_rules = new QPushButton("Auto-Assign Rules...", assign_box);
  auto_row->addWidget(btn_auto);
  auto_row->addWidget(btn_rules);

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
    int match_cnt = 0;
    for (const auto& v : cached_volumes_) {
      if (glob_match_name(g, QString::fromStdString(v.name))) ++match_cnt;
    }
    const auto ans = QMessageBox::question(
        this, "Confirm Bulk Material Assignment",
        QString("Assign material '%1' to %2 volume(s) matching '%3'?").arg(m).arg(match_cnt).arg(g));
    if (ans == QMessageBox::Yes) emit material_glob_requested(g, m);
  });
  connect(btn_auto, &QPushButton::clicked, this,
          &MaterialsPanel::auto_assign_cad_names_requested);
  connect(btn_rules, &QPushButton::clicked, this, &MaterialsPanel::open_rules_dialog);

  aform->addRow("Name:", mat_name_edit_);
  aform->addRow("", mat_valid_lbl_);
  aform->addRow("Glob:", glob_edit_);
  aform->addRow(btn_row);
  aform->addRow(auto_row);
  root->addWidget(assign_box);

  // Plane Boundary Condition selector with "Pick Planar Face in Viewport" (GUI-3.9)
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
  auto* bc_btns = new QHBoxLayout();
  auto* btn_bc = new QPushButton("Assign Plane BC", bc_box);
  auto* btn_pick_face = new QPushButton("From Selected Surface", bc_box);
  bc_btns->addWidget(btn_bc);
  bc_btns->addWidget(btn_pick_face);
  connect(btn_bc, &QPushButton::clicked, this, [this] {
    emit assign_plane_bc_requested(bc_axis_->currentIndex(), bc_offset_->value(),
                                   bc_kind_->currentText(), bc_tol_->value());
  });
  connect(btn_pick_face, &QPushButton::clicked, this, [this] {
    emit pick_planar_face_requested(bc_axis_->currentIndex(), bc_kind_->currentText(),
                                    bc_tol_->value());
  });
  bform->addRow("Plane:", bc_axis_);
  bform->addRow("Offset:", bc_offset_);
  bform->addRow("Kind:", bc_kind_);
  bform->addRow("Tol:", bc_tol_);
  bform->addRow(bc_btns);
  root->addWidget(bc_box);

  update_name_validation(mat_name_edit_->text());
}

void MaterialsPanel::set_plane_offset_from_point(int axis, double coord) {
  if (bc_axis_ && axis >= 0 && axis < 3) bc_axis_->setCurrentIndex(axis);
  if (bc_offset_) bc_offset_->setValue(coord);
}

void MaterialsPanel::open_rules_dialog() {
  AutoAssignRulesDialog dlg(cached_volumes_, this);
  if (dlg.exec() == QDialog::Accepted && !dlg.proposed_assignments().empty()) {
    emit auto_assign_rules_applied(dlg.proposed_assignments());
  }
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

  mat_table_->blockSignals(true);
  mat_table_->setRowCount(static_cast<int>(counts.size()));
  int row = 0;
  for (const auto& [mat, count] : counts) {
    const QString label = mat.empty() ? "<unassigned>" : QString::fromStdString(mat);
    auto* name_item = new QTableWidgetItem(
        make_swatch_icon(swatch_for_material(mat, custom_colors_)), label);
    name_item->setData(Qt::UserRole, QString::fromStdString(mat));
    name_item->setFlags(name_item->flags() & ~Qt::ItemIsEditable);
    auto* cnt_item = new QTableWidgetItem(QString::number(count));
    cnt_item->setTextAlignment(Qt::AlignCenter);
    cnt_item->setFlags(cnt_item->flags() & ~Qt::ItemIsEditable);

    const Tokens& tok = active_tokens();
    QString status = "OK";
    QColor status_col(tok.status_pass);
    if (mat.empty()) {
      status = "Missing";
      status_col = QColor(tok.status_warn);
    } else if (mat.size() > 27) {
      status = ">27ch";
      status_col = QColor(tok.status_error);
    }
    auto* st_item = new QTableWidgetItem(status);
    st_item->setForeground(status_col);
    st_item->setTextAlignment(Qt::AlignCenter);
    st_item->setFlags(st_item->flags() & ~Qt::ItemIsEditable);

    auto* note_item = new QTableWidgetItem(material_notes_[mat]);
    mat_table_->setItem(row, 0, name_item);
    mat_table_->setItem(row, 1, cnt_item);
    mat_table_->setItem(row, 2, st_item);
    mat_table_->setItem(row, 3, note_item);
    ++row;
  }
  mat_table_->blockSignals(false);
}

}  // namespace cad2dagmc::gui
