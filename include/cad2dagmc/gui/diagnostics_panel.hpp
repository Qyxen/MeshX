// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QLabel>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QWidget>

#include <cstdint>
#include <vector>

#include "cad2dagmc/api/project.hpp"

namespace cad2dagmc::gui {

// Clickable table of verification diagnostics with camera fly-to.
class DiagnosticsPanel : public QWidget {
  Q_OBJECT
 public:
  explicit DiagnosticsPanel(QWidget* parent = nullptr);

  void set_issues(const std::vector<api::IssueSummary>& issues);

 signals:
  void issue_activated(std::uint32_t entity_id, Vec3 location);

 private:
  std::vector<api::IssueSummary> issues_;
  QTableWidget* table_ = nullptr;
};

// Executive KPI Verification Report dashboard + full text report.
class ReportPanel : public QWidget {
  Q_OBJECT
 public:
  explicit ReportPanel(QWidget* parent = nullptr);

  void set_report(const api::VerifySummary& summary);

 private:
  QLabel* kpi_watertight_ = nullptr;
  QLabel* kpi_vols_ = nullptr;
  QLabel* kpi_surfs_ = nullptr;
  QLabel* kpi_tris_ = nullptr;
  QLabel* kpi_open_ = nullptr;
  QLabel* kpi_leaks_ = nullptr;
  QLabel* kpi_overlaps_ = nullptr;
  QPlainTextEdit* report_text_ = nullptr;
};

}  // namespace cad2dagmc::gui
