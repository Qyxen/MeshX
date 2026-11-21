// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/command_dock.hpp"
#include "cad2dagmc/gui/command_exec.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QTabBar>
#include <QTextCursor>
#include <QTextStream>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace cad2dagmc::gui {
namespace {
constexpr const char* kPrompt = "cad2dagmc> ";
QString ts_prefix(const char* level) {
  return QString("[%1] [%2] ")
      .arg(QDateTime::currentDateTime().toString("HH:mm:ss"), level);
}
QFont compact_mono_font() {
  QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  const double app_pt = QApplication::font().pointSizeF();
  const double base = (f.pointSizeF() > 0.0) ? f.pointSizeF() : 10.0;
  const double target = (app_pt > 0.0) ? std::min(app_pt, base - 2.0) : (base - 2.0);
  f.setPointSizeF(std::max(7.5, std::min(8.0, target)));
  f.setWeight(QFont::Normal);
  return f;
}
}  // namespace

CommandReplEdit::CommandReplEdit(QWidget* parent) : QPlainTextEdit(parent) {
  setFont(compact_mono_font());
  setUndoRedoEnabled(false);
  insert_prompt();
}

void CommandReplEdit::insert_prompt() {
  QTextCursor c = textCursor();
  c.movePosition(QTextCursor::End);
  c.insertText(kPrompt);
  setTextCursor(c);
  prompt_pos_ = c.position();
}

QString CommandReplEdit::current_input() const {
  const QString full = toPlainText();
  return (prompt_pos_ <= full.size()) ? full.mid(prompt_pos_) : QString();
}

void CommandReplEdit::replace_current_input(const QString& text) {
  QTextCursor c = textCursor();
  c.setPosition(prompt_pos_);
  c.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
  c.insertText(text);
  setTextCursor(c);
}

void CommandReplEdit::append_output(const QString& text) {
  const QString saved = current_input();
  QTextCursor c = textCursor();
  c.setPosition(prompt_pos_ - static_cast<int>(std::strlen(kPrompt)));
  c.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
  c.removeSelectedText();
  if (!text.isEmpty()) {
    c.insertText(text);
    if (!text.endsWith('\n')) c.insertText("\n");
  }
  c.insertText(kPrompt);
  prompt_pos_ = c.position();
  c.insertText(saved);
  setTextCursor(c);
  ensureCursorVisible();
}

void CommandReplEdit::clear_console() {
  clear();
  insert_prompt();
}

void CommandReplEdit::keyPressEvent(QKeyEvent* event) {
  if (event->key() == Qt::Key_L && (event->modifiers() & Qt::ControlModifier)) {
    clear_console();
    return;
  }
  if (textCursor().position() < prompt_pos_) {
    QTextCursor c = textCursor();
    c.movePosition(QTextCursor::End);
    setTextCursor(c);
  }
  if (event->key() == Qt::Key_Backspace && textCursor().position() <= prompt_pos_) {
    return;
  }
  if (event->key() == Qt::Key_Up) {
    if (!history_.isEmpty() && history_idx_ > 0) {
      --history_idx_;
      replace_current_input(history_[history_idx_]);
    }
    return;
  }
  if (event->key() == Qt::Key_Down) {
    if (history_idx_ + 1 < history_.size()) {
      ++history_idx_;
      replace_current_input(history_[history_idx_]);
    } else {
      history_idx_ = history_.size();
      replace_current_input("");
    }
    return;
  }
  if (event->key() == Qt::Key_Tab) {
    const QString cur = current_input().trimmed();
    if (!cur.isEmpty()) {
      for (const QString& word : completions_) {
        if (word.startsWith(cur, Qt::CaseInsensitive)) {
          replace_current_input(word + " ");
          break;
        }
      }
    }
    return;
  }
  if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
    const QString cmd = current_input().trimmed();
    QTextCursor c = textCursor();
    c.movePosition(QTextCursor::End);
    c.insertText("\n");
    setTextCursor(c);
    if (!cmd.isEmpty()) {
      history_.append(cmd);
      history_idx_ = history_.size();
      insert_prompt();
      emit command_submitted(cmd);
    } else {
      insert_prompt();
    }
    return;
  }
  QPlainTextEdit::keyPressEvent(event);
}

CommandDockWidget::CommandDockWidget(QWidget* parent) : QWidget(parent) {
  setMinimumWidth(180);
  setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
  auto* main_lay = new QVBoxLayout(this);
  main_lay->setContentsMargins(0, 0, 0, 0);
  main_lay->setSpacing(0);

  tabs_ = new QTabWidget(this);
  tabs_->setTabPosition(QTabWidget::South);
  tabs_->setProperty("south", true);
  tabs_->setUsesScrollButtons(true);
  tabs_->setMinimumWidth(0);
  tabs_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
  tabs_->tabBar()->setExpanding(false);

  // 1. Console tab (clean terminal REPL; actions live on the tab corner bar)
  repl_ = new CommandReplEdit(tabs_);
  repl_->set_completions(known_command_names());
  repl_->setToolTip("Type a command at cad2dagmc> (Tab=complete, Up/Down=history, Ctrl+L=clear, 'help')");
  connect(repl_, &CommandReplEdit::command_submitted, this,
          &CommandDockWidget::command_requested);
  tabs_->addTab(repl_, "Console");

  auto* corner = new QWidget(tabs_);
  auto* c_lay = new QHBoxLayout(corner);
  c_lay->setContentsMargins(0, 2, 4, 2);
  c_lay->setSpacing(3);
  auto make_cbtn = [&](const QString& text, const QString& tip) {
    auto* b = new QToolButton(corner);
    b->setText(text);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    b->setFixedHeight(20);
    c_lay->addWidget(b);
    return b;
  };
  auto* btn_copy = make_cbtn("Copy", "Copy console log");
  auto* btn_clear = make_cbtn("Clear", "Clear console (Ctrl+L)");
  auto* btn_save_log = make_cbtn("Save", "Save console log...");
  auto* btn_hide = make_cbtn("×", "Hide console (F12)");
  connect(btn_copy, &QToolButton::clicked, this, [this] {
    QApplication::clipboard()->setText(repl_->toPlainText());
  });
  connect(btn_clear, &QToolButton::clicked, repl_, &CommandReplEdit::clear_console);
  connect(btn_save_log, &QToolButton::clicked, this, [this] {
    const QString path = QFileDialog::getSaveFileName(
        this, "Save Console Log", "cad2dagmc_console.log", "Log Files (*.log *.txt)");
    if (path.isEmpty()) return;
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
      QTextStream out(&f);
      out << repl_->toPlainText();
    }
  });
  connect(btn_hide, &QToolButton::clicked, this, &CommandDockWidget::close_requested);
  tabs_->setCornerWidget(corner, Qt::BottomRightCorner);

  // 2. Problems tab (GUI-5.3)
  diagnostics_ = new DiagnosticsPanel(tabs_);
  connect(diagnostics_, &DiagnosticsPanel::issue_activated, this,
          &CommandDockWidget::diagnostic_activated);
  connect(diagnostics_, &DiagnosticsPanel::fix_action_requested, this,
          &CommandDockWidget::command_requested);
  diag_tab_idx_ = tabs_->addTab(diagnostics_, "Problems (0)");

  // 3. Script tab
  auto* script_page = new QWidget(tabs_);
  auto* s_lay = new QVBoxLayout(script_page);
  s_lay->setContentsMargins(4, 4, 4, 4);
  auto* s_bar = new QHBoxLayout();
  auto* btn_run = new QPushButton("Run Script", script_page);
  btn_run->setProperty("primary", true);
  auto* btn_open = new QPushButton("Open...", script_page);
  auto* btn_save = new QPushButton("Save...", script_page);
  s_bar->addWidget(btn_run);
  s_bar->addWidget(btn_open);
  s_bar->addWidget(btn_save);
  s_bar->addStretch();

  script_editor_ = new QPlainTextEdit(script_page);
  script_editor_->setFont(compact_mono_font());
  script_editor_->setPlaceholderText(
      "# Enter cad2dagmc commands (one per line):\n"
      "# import model.step\n# heal 1e-6\n# imprint 0 priority\n"
      "# material * steel\n# facet 0.01 15\n# verify 1000\n# export model.h5m\n");

  connect(btn_run, &QPushButton::clicked, this, [this] {
    QStringList cmds;
    for (const QString& line : script_editor_->toPlainText().split('\n')) {
      const QString trimmed = line.trimmed();
      if (!trimmed.isEmpty() && !trimmed.startsWith('#')) cmds.append(trimmed);
    }
    if (!cmds.isEmpty()) emit script_requested(cmds);
  });
  connect(btn_open, &QPushButton::clicked, this, [this] {
    const QString path = QFileDialog::getOpenFileName(
        this, "Open Script", "", "Scripts (*.c2d *.txt *.jou);;All Files (*)");
    if (path.isEmpty()) return;
    std::ifstream in{path.toStdString()};
    std::ostringstream buf;
    buf << in.rdbuf();
    script_editor_->setPlainText(QString::fromStdString(buf.str()));
  });
  connect(btn_save, &QPushButton::clicked, this, [this] {
    const QString path = QFileDialog::getSaveFileName(
        this, "Save Script", "workflow.c2d", "cad2dagmc Script (*.c2d)");
    if (path.isEmpty()) return;
    std::ofstream out{path.toStdString()};
    out << script_editor_->toPlainText().toStdString();
  });

  s_lay->addLayout(s_bar);
  s_lay->addWidget(script_editor_, 1);
  tabs_->addTab(script_page, "Script");

  // 4. Verification Report KPI & Per-Volume Breakdown tab (GUI-5.4)
  report_ = new ReportPanel(tabs_);
  tabs_->addTab(report_, "Report");

  // 5. Error & History tabs
  error_view_ = new QPlainTextEdit(tabs_);
  error_view_->setReadOnly(true);
  error_view_->setFont(compact_mono_font());
  tabs_->addTab(error_view_, "Errors");

  auto* hist_page = new QWidget(tabs_);
  auto* h_lay = new QVBoxLayout(hist_page);
  h_lay->setContentsMargins(4, 4, 4, 4);
  h_lay->setSpacing(4);
  auto* h_bar = new QHBoxLayout();
  history_combo_ = new QComboBox(hist_page);
  history_combo_->setEditable(true);
  history_combo_->setPlaceholderText("History replay...");
  connect(history_combo_, &QComboBox::textActivated, this, [this](const QString& cmd) {
    if (!cmd.trimmed().isEmpty()) emit command_requested(cmd.trimmed());
  });
  h_bar->addWidget(new QLabel("Replay:", hist_page));
  h_bar->addWidget(history_combo_, 1);
  history_list_ = new QListWidget(hist_page);
  history_list_->setFont(compact_mono_font());
  connect(history_list_, &QListWidget::itemDoubleClicked, this,
          [this](QListWidgetItem* item) {
            if (item) emit command_requested(item->text());
          });
  h_lay->addLayout(h_bar);
  h_lay->addWidget(history_list_, 1);
  tabs_->addTab(hist_page, "History");

  main_lay->addWidget(tabs_);
}

void CommandDockWidget::set_verify_summary(const api::VerifySummary& summary,
                                           const std::vector<api::VolumeSummary>& volumes) {
  diagnostics_->set_issues(summary.issues);
  report_->set_report(summary, volumes);
  if (diag_tab_idx_ >= 0) {
    tabs_->setTabText(diag_tab_idx_,
                      QString("Problems (%1)").arg(summary.issues.size()));
  }
}

void CommandDockWidget::log_info(const QString& text) {
  repl_->append_output(ts_prefix("INFO") + text);
}

void CommandDockWidget::log_warning(const QString& text) {
  repl_->append_output(ts_prefix("WARN") + text);
}

void CommandDockWidget::log_error(const QString& text) {
  const QString line = ts_prefix("ERROR") + text;
  repl_->append_output(line);
  error_view_->appendPlainText(line);
  emit error_logged();
}

void CommandDockWidget::echo_command(const QString& cmd, bool ok) {
  history_list_->addItem(cmd);
  history_list_->scrollToBottom();
  if (history_combo_ && history_combo_->findText(cmd) < 0) {
    history_combo_->insertItem(0, cmd);
  }
  repl_->append_output(ts_prefix(ok ? "OK" : "FAIL") + "Finished Command: " + cmd);
}

}  // namespace cad2dagmc::gui
