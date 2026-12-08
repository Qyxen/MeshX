// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QString>
#include <QWidget>

namespace meshx::gui {

// Compact in-app AI assistant tab for the bottom Console & Diagnostics dock.
// Delegates multi-provider tool calling to `meshx.chat_agent` via QProcess,
// driving the live GUI window over AgentBridge's UNIX socket.
class ChatPanel : public QWidget {
  Q_OBJECT
 public:
  explicit ChatPanel(QWidget* parent = nullptr);
  ~ChatPanel() override;

  void set_bridge_socket(const QString& socket_path) { bridge_socket_ = socket_path; }
  QString bridge_socket() const { return bridge_socket_; }

  QString provider() const;
  QString model() const;
  QString transcript_text() const;
  bool is_running() const { return proc_ != nullptr; }

  void set_provider(const QString& provider_id);
  void open_settings_dialog();
  void clear_chat();

  static QString default_model_for(const QString& provider_id);
  static QString default_base_url_for(const QString& provider_id);

 private slots:
  void on_send();
  void on_stop();
  void on_provider_changed(int index);
  void on_proc_stdout();
  void on_proc_finished(int exit_code, QProcess::ExitStatus status);

 private:
  void load_settings();
  void save_provider_selection();
  void append_line(const QString& prefix, const QString& text);
  void handle_event_line(const QByteArray& line);
  void set_running_ui(bool running, const QString& status_text = QString());

  QComboBox* provider_combo_ = nullptr;
  QLineEdit* model_edit_ = nullptr;
  QCheckBox* include_state_cb_ = nullptr;
  QPushButton* keys_btn_ = nullptr;
  QLabel* status_lbl_ = nullptr;
  QPlainTextEdit* transcript_ = nullptr;
  QLineEdit* input_edit_ = nullptr;
  QPushButton* send_btn_ = nullptr;
  QPushButton* stop_btn_ = nullptr;

  QProcess* proc_ = nullptr;
  QByteArray stdout_buf_;
  QString bridge_socket_;
  QString last_default_model_;
  QString last_assistant_text_;
  QJsonArray history_;
};

}  // namespace meshx::gui
