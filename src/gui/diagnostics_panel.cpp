// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/diagnostics_panel.hpp"

#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QStyle>
#include <QTextStream>
#include <QVBoxLayout>

#include "cad2dagmc/gui/design_tokens.hpp"

namespace cad2dagmc::gui {
namespace {

void set_label_role(QLabel* lbl, const char* role) {
  lbl->setProperty("role", role);
  lbl->style()->unpolish(lbl);
  lbl->style()->polish(lbl);
}

QLabel* make_kpi_card(const QString& title, QWidget* parent, QHBoxLayout* row) {
  auto* card = new QFrame(parent);
  card->setFrameShape(QFrame::StyledPanel);
  auto* lay = new QVBoxLayout(card);
  lay->setContentsMargins(8, 4, 8, 4);
  lay->setSpacing(1);

  auto* lbl_title = new QLabel(title, card);
  lbl_title->setProperty("role", "kpi-title");
  auto* lbl_val = new QLabel("—", card);
  lbl_val->setProperty("role", "kpi-val");
  lay->addWidget(lbl_title);
  lay->addWidget(lbl_val);
  row->addWidget(card);
  return lbl_val;
}

}  // namespace

DiagnosticsPanel::DiagnosticsPanel(QWidget* parent) : QWidget(parent) {
  auto* lay = new QVBoxLayout(this);
  lay->setContentsMargins(0, 0, 0, 0);

  table_ = new QTableWidget(0, 5, this);
  table_->setHorizontalHeaderLabels({"Severity", "Code", "Entity", "Location", "Message"});
  table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
  table_->verticalHeader()->setVisible(false);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);

  auto activate_row = [this](int row, int) {
    if (row >= 0 && row < static_cast<int>(issues_.size())) {
      emit issue_activated(issues_[row].entity_id, issues_[row].location);
    }
  };
  connect(table_, &QTableWidget::cellClicked, this, activate_row);
  connect(table_, &QTableWidget::cellActivated, this, activate_row);
  lay->addWidget(table_);
}

void DiagnosticsPanel::set_issues(const std::vector<api::IssueSummary>& issues) {
  issues_ = issues;
  table_->setRowCount(static_cast<int>(issues.size()));
  const Tokens& tok = active_tokens();
  for (int i = 0; i < static_cast<int>(issues.size()); ++i) {
    const auto& iss = issues[i];
    const QString sev = QString::fromStdString(iss.severity).toUpper();
    auto* sev_item = new QTableWidgetItem(sev);
    if (sev == "ERROR") sev_item->setForeground(QColor(tok.status_error));
    else if (sev == "WARN" || sev == "WARNING") sev_item->setForeground(QColor(tok.status_warn));
    else sev_item->setForeground(QColor(tok.status_info));

    auto* code_item = new QTableWidgetItem(QString::fromStdString(iss.code));
    auto* ent_item = new QTableWidgetItem(
        iss.entity_id ? QString("#%1").arg(iss.entity_id) : "—");
    auto* loc_item = new QTableWidgetItem(QString("(%1, %2, %3)")
                                              .arg(iss.location.x, 0, 'g', 4)
                                              .arg(iss.location.y, 0, 'g', 4)
                                              .arg(iss.location.z, 0, 'g', 4));
    auto* msg_item = new QTableWidgetItem(QString::fromStdString(iss.message));

    table_->setItem(i, 0, sev_item);
    table_->setItem(i, 1, code_item);
    table_->setItem(i, 2, ent_item);
    table_->setItem(i, 3, loc_item);
    table_->setItem(i, 4, msg_item);
  }
}

ReportPanel::ReportPanel(QWidget* parent) : QWidget(parent) {
  auto* lay = new QVBoxLayout(this);
  lay->setContentsMargins(4, 4, 4, 4);
  lay->setSpacing(6);

  auto* kpi_row = new QHBoxLayout();
  kpi_row->setSpacing(6);
  kpi_watertight_ = make_kpi_card("Watertight", this, kpi_row);
  kpi_vols_ = make_kpi_card("Volumes", this, kpi_row);
  kpi_surfs_ = make_kpi_card("Surfaces", this, kpi_row);
  kpi_tris_ = make_kpi_card("Triangles", this, kpi_row);
  kpi_open_ = make_kpi_card("Open Edges", this, kpi_row);
  kpi_leaks_ = make_kpi_card("Ray Leaks", this, kpi_row);
  kpi_overlaps_ = make_kpi_card("Overlaps", this, kpi_row);

  auto* btn_export = new QPushButton("Export Report...", this);
  connect(btn_export, &QPushButton::clicked, this, [this] {
    const QString path = QFileDialog::getSaveFileName(
        this, "Export Verification Report", "verify_report.txt", "Text Files (*.txt)");
    if (path.isEmpty()) return;
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
      QTextStream out(&f);
      out << report_text_->toPlainText();
    }
  });
  kpi_row->addStretch();
  kpi_row->addWidget(btn_export);
  lay->addLayout(kpi_row);

  report_text_ = new QPlainTextEdit(this);
  report_text_->setReadOnly(true);
  report_text_->setPlaceholderText("Run Verify to populate the verification report...");
  lay->addWidget(report_text_, 1);
}

void ReportPanel::set_report(const api::VerifySummary& s) {
  kpi_watertight_->setText(s.watertight ? "YES" : "NO");
  set_label_role(kpi_watertight_, s.watertight ? "pass" : "error");
  kpi_vols_->setText(QString::number(s.total_volumes));
  kpi_surfs_->setText(QString::number(s.total_surfaces));
  kpi_tris_->setText(QString::number(s.total_triangles));
  kpi_open_->setText(QString::number(s.total_open_edges));
  set_label_role(kpi_open_, s.total_open_edges == 0 ? "pass" : "error");
  kpi_leaks_->setText(QString::number(s.total_ray_leaks));
  kpi_overlaps_->setText(QString::number(s.total_faceted_overlaps));
  report_text_->setPlainText(QString::fromStdString(s.text_report));
}

}  // namespace cad2dagmc::gui
