// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QListWidget>
#include <QPlainTextEdit>
#include <QStringList>
#include <QTabWidget>
#include <QWidget>

#include "cad2dagmc/api/project.hpp"
#include "cad2dagmc/gui/diagnostics_panel.hpp"

namespace cad2dagmc::gui {

// Interactive "cad2dagmc>" REPL text widget with Tab autocomplete, Up/Down
// command history, and Ctrl+L clear.
class CommandReplEdit : public QPlainTextEdit {
  Q_OBJECT
 public:
  explicit CommandReplEdit(QWidget* parent = nullptr);

  void set_completions(const QStringList& words) { completions_ = words; }
  void append_output(const QString& text);
  void clear_console();

 signals:
  void command_submitted(const QString& command);

 protected:
  void keyPressEvent(QKeyEvent* event) override;

 private:
  void insert_prompt();
  QString current_input() const;
  void replace_current_input(const QString& text);

  int prompt_pos_ = 0;
  QStringList history_;
  int history_idx_ = 0;
  QStringList completions_;
};

// AGroX-style bottom Command Line dock with Command | Error | History | Script tabs.
class CommandDockWidget : public QWidget {
  Q_OBJECT
 public:
  explicit CommandDockWidget(QWidget* parent = nullptr);

  void log_info(const QString& text);
  void log_error(const QString& text);
  void echo_command(const QString& cmd, bool ok = true);
  void set_verify_summary(const api::VerifySummary& summary);
  void clear_console() { repl_->clear_console(); }

 signals:
  void command_requested(const QString& command);
  void script_requested(const QStringList& commands);
  void diagnostic_activated(std::uint32_t entity_id, Vec3 location);
  void error_logged();

 private:
  QTabWidget* tabs_ = nullptr;
  CommandReplEdit* repl_ = nullptr;
  QPlainTextEdit* error_view_ = nullptr;
  QListWidget* history_list_ = nullptr;
  QPlainTextEdit* script_editor_ = nullptr;
  DiagnosticsPanel* diagnostics_ = nullptr;
  ReportPanel* report_ = nullptr;
  int diag_tab_idx_ = -1;
};

}  // namespace cad2dagmc::gui
