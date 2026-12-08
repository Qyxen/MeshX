// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/chat_panel.hpp"

#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QSettings>
#include <QVBoxLayout>

namespace meshx::gui {

namespace {

QString find_python_bin() {
  const QString env_py = qEnvironmentVariable("MESHX_PYTHON");
  if (!env_py.isEmpty() && QFileInfo::exists(env_py)) return env_py;
  QSettings cfg("meshx", "meshx-gui");
  const QString saved = cfg.value("pythonCadExecutable").toString().trimmed();
  if (!saved.isEmpty() && QFileInfo::exists(saved)) return saved;
  return QStringLiteral("python3");
}

QString find_chat_script() {
  const QString env_s = qEnvironmentVariable("MESHX_CHAT_SCRIPT");
  if (!env_s.isEmpty() && QFileInfo::exists(env_s)) return env_s;

  QDir app_dir(QCoreApplication::applicationDirPath());
  for (int i = 0; i < 4; ++i) {
    const QString cand = app_dir.filePath("python/meshx/chat_agent.py");
    if (QFileInfo::exists(cand)) return cand;
    if (!app_dir.cdUp()) break;
  }
  const QString cwd_cand = QDir::current().filePath("python/meshx/chat_agent.py");
  if (QFileInfo::exists(cwd_cand)) return cwd_cand;
  return {};
}

QString find_python_root() {
  const QString script = find_chat_script();
  if (!script.isEmpty()) {
    QDir d = QFileInfo(script).dir();
    if (d.cdUp()) return d.absolutePath();
  }
  return {};
}

}  // namespace

QString ChatPanel::default_model_for(const QString& provider_id) {
  if (provider_id == "openai") return QStringLiteral("gpt-4o-mini");
  if (provider_id == "anthropic") return QStringLiteral("claude-sonnet-4-20250514");
  if (provider_id == "ollama") return QStringLiteral("qwen2.5-coder:7b");
  return QStringLiteral("gemini-2.5-flash");
}

QString ChatPanel::default_base_url_for(const QString& provider_id) {
  if (provider_id == "openai") return QStringLiteral("https://api.openai.com/v1");
  if (provider_id == "anthropic") return QStringLiteral("https://api.anthropic.com/v1");
  if (provider_id == "ollama") return QStringLiteral("http://localhost:11434/v1");
  return QStringLiteral("https://generativelanguage.googleapis.com/v1beta");
}

ChatPanel::ChatPanel(QWidget* parent) : QWidget(parent) {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(4, 4, 4, 4);
  root->setSpacing(4);

  auto* top = new QHBoxLayout();
  top->setSpacing(6);

  top->addWidget(new QLabel("Provider:", this));
  provider_combo_ = new QComboBox(this);
  provider_combo_->setObjectName("ChatProviderCombo");
  provider_combo_->addItem("Gemini", "gemini");
  provider_combo_->addItem("OpenAI", "openai");
  provider_combo_->addItem("Anthropic", "anthropic");
  provider_combo_->addItem("Ollama (Local)", "ollama");
  top->addWidget(provider_combo_);

  top->addWidget(new QLabel("Model:", this));
  model_edit_ = new QLineEdit(this);
  model_edit_->setObjectName("ChatModelEdit");
  model_edit_->setMinimumWidth(140);
  model_edit_->setMaximumWidth(230);
  top->addWidget(model_edit_);

  include_state_cb_ = new QCheckBox("Attach state", this);
  include_state_cb_->setChecked(true);
  include_state_cb_->setToolTip("Include live volumes, selection, and watertight status with each prompt");
  top->addWidget(include_state_cb_);

  keys_btn_ = new QPushButton("Keys / API...", this);
  keys_btn_->setObjectName("ChatKeysButton");
  keys_btn_->setToolTip("Configure BYOK API keys or local Ollama endpoint");
  top->addWidget(keys_btn_);

  status_lbl_ = new QLabel("Idle", this);
  status_lbl_->setProperty("role", "muted");
  top->addWidget(status_lbl_, 1);

  transcript_ = new QPlainTextEdit(this);
  transcript_->setObjectName("ChatTranscript");
  transcript_->setReadOnly(true);
  transcript_->setPlaceholderText(
      "Ask MeshX AI to inspect CAD, delete plasma volumes, fix overlaps, assign materials, facet, verify, or mesh.\n"
      "Set GEMINI_API_KEY / OPENAI_API_KEY / ANTHROPIC_API_KEY, configure Keys/API..., or select Ollama (Local).");

  auto* bottom = new QHBoxLayout();
  bottom->setSpacing(4);
  input_edit_ = new QLineEdit(this);
  input_edit_->setObjectName("ChatInputEdit");
  input_edit_->setPlaceholderText("Ask MeshX AI (e.g., 'inspect model, assign steel & water, facet, and verify')...");
  send_btn_ = new QPushButton("Send", this);
  send_btn_->setObjectName("ChatSendButton");
  send_btn_->setProperty("primary", true);
  stop_btn_ = new QPushButton("Stop", this);
  stop_btn_->setObjectName("ChatStopButton");
  stop_btn_->setEnabled(false);

  bottom->addWidget(input_edit_, 1);
  bottom->addWidget(send_btn_);
  bottom->addWidget(stop_btn_);

  root->addLayout(top);
  root->addWidget(transcript_, 1);
  root->addLayout(bottom);

  load_settings();

  connect(provider_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, &ChatPanel::on_provider_changed);
  connect(model_edit_, &QLineEdit::editingFinished, this, &ChatPanel::save_provider_selection);
  connect(keys_btn_, &QPushButton::clicked, this, &ChatPanel::open_settings_dialog);
  connect(send_btn_, &QPushButton::clicked, this, &ChatPanel::on_send);
  connect(input_edit_, &QLineEdit::returnPressed, this, &ChatPanel::on_send);
  connect(stop_btn_, &QPushButton::clicked, this, &ChatPanel::on_stop);
}

ChatPanel::~ChatPanel() {
  if (proc_) {
    proc_->kill();
    proc_->waitForFinished(1000);
  }
}

QString ChatPanel::provider() const {
  return provider_combo_ ? provider_combo_->currentData().toString() : QStringLiteral("gemini");
}

QString ChatPanel::model() const {
  return model_edit_ ? model_edit_->text().trimmed() : QString();
}

QString ChatPanel::transcript_text() const {
  return transcript_ ? transcript_->toPlainText() : QString();
}

void ChatPanel::set_provider(const QString& provider_id) {
  if (!provider_combo_) return;
  const int idx = provider_combo_->findData(provider_id.toLower());
  if (idx >= 0) provider_combo_->setCurrentIndex(idx);
}

void ChatPanel::clear_chat() {
  history_ = QJsonArray();
  last_assistant_text_.clear();
  if (transcript_) transcript_->clear();
}

void ChatPanel::load_settings() {
  QSettings cfg("meshx", "meshx-gui");
  const QString pid = cfg.value("aiChat/provider", "gemini").toString();
  const int idx = provider_combo_->findData(pid);
  provider_combo_->blockSignals(true);
  if (idx >= 0) provider_combo_->setCurrentIndex(idx);
  provider_combo_->blockSignals(false);

  const QString active_pid = provider();
  const QString def_m = default_model_for(active_pid);
  last_default_model_ = def_m;
  model_edit_->setText(cfg.value("aiChat/" + active_pid + "/model", def_m).toString());
  include_state_cb_->setChecked(cfg.value("aiChat/includeState", true).toBool());
}

void ChatPanel::save_provider_selection() {
  QSettings cfg("meshx", "meshx-gui");
  const QString pid = provider();
  cfg.setValue("aiChat/provider", pid);
  cfg.setValue("aiChat/" + pid + "/model", model_edit_->text().trimmed());
  cfg.setValue("aiChat/includeState", include_state_cb_->isChecked());
}

void ChatPanel::on_provider_changed(int) {
  const QString pid = provider();
  QSettings cfg("meshx", "meshx-gui");
  const QString def_m = default_model_for(pid);
  const QString cur = model_edit_->text().trimmed();
  const QString saved = cfg.value("aiChat/" + pid + "/model").toString();
  if (!saved.isEmpty()) {
    model_edit_->setText(saved);
  } else if (cur.isEmpty() || cur == last_default_model_) {
    model_edit_->setText(def_m);
  }
  last_default_model_ = def_m;
  save_provider_selection();
}

void ChatPanel::open_settings_dialog() {
  QSettings cfg("meshx", "meshx-gui");
  QDialog dlg(this);
  dlg.setWindowTitle("AI Assistant — BYOK Provider Settings");
  dlg.setMinimumWidth(460);
  auto* lay = new QVBoxLayout(&dlg);
  auto* form = new QFormLayout();

  auto* gem_key = new QLineEdit(cfg.value("aiChat/gemini/apiKey").toString(), &dlg);
  gem_key->setEchoMode(QLineEdit::Password);
  gem_key->setPlaceholderText("Overrides GEMINI_API_KEY / GOOGLE_API_KEY");

  auto* oai_key = new QLineEdit(cfg.value("aiChat/openai/apiKey").toString(), &dlg);
  oai_key->setEchoMode(QLineEdit::Password);
  oai_key->setPlaceholderText("Overrides OPENAI_API_KEY");

  auto* ant_key = new QLineEdit(cfg.value("aiChat/anthropic/apiKey").toString(), &dlg);
  ant_key->setEchoMode(QLineEdit::Password);
  ant_key->setPlaceholderText("Overrides ANTHROPIC_API_KEY");

  auto* oai_url = new QLineEdit(
      cfg.value("aiChat/openai/baseUrl", default_base_url_for("openai")).toString(), &dlg);
  auto* oll_url = new QLineEdit(
      cfg.value("aiChat/ollama/baseUrl", default_base_url_for("ollama")).toString(), &dlg);

  form->addRow("Gemini API Key:", gem_key);
  form->addRow("OpenAI API Key:", oai_key);
  form->addRow("OpenAI Base URL:", oai_url);
  form->addRow("Anthropic API Key:", ant_key);
  form->addRow("Ollama Base URL:", oll_url);

  auto* note = new QLabel(
      "API keys are stored locally via QSettings and sent only over stdin to the local chat worker.\n"
      "Leave a key blank to use environment variables or local Ollama without a key.",
      &dlg);
  note->setWordWrap(true);
  note->setProperty("role", "muted");

  auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
  connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
  connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

  lay->addLayout(form);
  lay->addWidget(note);
  lay->addWidget(btns);

  if (dlg.exec() == QDialog::Accepted) {
    cfg.setValue("aiChat/gemini/apiKey", gem_key->text().trimmed());
    cfg.setValue("aiChat/openai/apiKey", oai_key->text().trimmed());
    cfg.setValue("aiChat/openai/baseUrl", oai_url->text().trimmed());
    cfg.setValue("aiChat/anthropic/apiKey", ant_key->text().trimmed());
    cfg.setValue("aiChat/ollama/baseUrl", oll_url->text().trimmed());
  }
}

void ChatPanel::append_line(const QString& prefix, const QString& text) {
  if (!transcript_) return;
  if (!transcript_->toPlainText().isEmpty()) transcript_->appendPlainText("");
  transcript_->appendPlainText(prefix + text);
}

void ChatPanel::set_running_ui(bool running, const QString& status_text) {
  if (send_btn_) send_btn_->setEnabled(!running);
  if (stop_btn_) stop_btn_->setEnabled(running);
  if (input_edit_) input_edit_->setEnabled(!running);
  if (provider_combo_) provider_combo_->setEnabled(!running);
  if (status_lbl_ && !status_text.isEmpty()) status_lbl_->setText(status_text);
}

void ChatPanel::on_send() {
  if (proc_) return;
  const QString prompt = input_edit_->text().trimmed();
  if (prompt.isEmpty()) return;
  input_edit_->clear();
  save_provider_selection();

  append_line("You: ", prompt);
  QJsonObject user_msg;
  user_msg[QStringLiteral("role")] = QStringLiteral("user");
  user_msg[QStringLiteral("content")] = prompt;
  history_.append(user_msg);
  last_assistant_text_.clear();

  QSettings cfg("meshx", "meshx-gui");
  const QString pid = provider();
  QJsonObject req;
  req[QStringLiteral("provider")] = pid;
  req[QStringLiteral("model")] = model().isEmpty() ? default_model_for(pid) : model();
  req[QStringLiteral("api_key")] = cfg.value("aiChat/" + pid + "/apiKey").toString();
  const QString base_url = cfg.value("aiChat/" + pid + "/baseUrl").toString();
  if (!base_url.isEmpty()) req[QStringLiteral("base_url")] = base_url;
  if (!bridge_socket_.isEmpty()) req[QStringLiteral("socket_path")] = bridge_socket_;
  req[QStringLiteral("include_state")] = include_state_cb_->isChecked();
  req[QStringLiteral("messages")] = history_;

  proc_ = new QProcess(this);
  stdout_buf_.clear();
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  if (!bridge_socket_.isEmpty()) env.insert("MESHX_GUI_SOCKET", bridge_socket_);
  const QString py_root = find_python_root();
  if (!py_root.isEmpty()) {
    const QString prev = env.value("PYTHONPATH");
    env.insert("PYTHONPATH", prev.isEmpty() ? py_root : (py_root + ":" + prev));
  }
  proc_->setProcessEnvironment(env);

  connect(proc_, &QProcess::readyReadStandardOutput, this, &ChatPanel::on_proc_stdout);
  connect(proc_, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
          this, &ChatPanel::on_proc_finished);

  set_running_ui(true, "Thinking...");
  const QString script = find_chat_script();
  const QString py_bin = find_python_bin();
  if (!script.isEmpty()) {
    proc_->start(py_bin, {script});
  } else {
    proc_->start(py_bin, {"-m", "meshx.chat_agent"});
  }
  if (!proc_->waitForStarted(3000)) {
    append_line("Error: ", "Failed to launch Python chat worker (" + py_bin + ").");
    proc_->deleteLater();
    proc_ = nullptr;
    set_running_ui(false, "Idle");
    return;
  }
  proc_->write(QJsonDocument(req).toJson(QJsonDocument::Compact));
  proc_->closeWriteChannel();
}

void ChatPanel::on_stop() {
  if (!proc_) return;
  proc_->kill();
  append_line("System: ", "Cancelled request.");
}

void ChatPanel::on_proc_stdout() {
  if (!proc_) return;
  stdout_buf_.append(proc_->readAllStandardOutput());
  while (true) {
    const int idx = stdout_buf_.indexOf('\n');
    if (idx < 0) break;
    const QByteArray line = stdout_buf_.left(idx).trimmed();
    stdout_buf_.remove(0, idx + 1);
    if (!line.isEmpty()) handle_event_line(line);
  }
}

void ChatPanel::handle_event_line(const QByteArray& line) {
  const auto doc = QJsonDocument::fromJson(line);
  if (!doc.isObject()) return;
  const QJsonObject obj = doc.object();
  const QString ev = obj.value(QStringLiteral("event")).toString();
  if (ev == QStringLiteral("tool_call")) {
    const QString name = obj.value(QStringLiteral("name")).toString();
    const QString args_s = QString::fromUtf8(
        QJsonDocument(obj.value(QStringLiteral("arguments")).toObject()).toJson(QJsonDocument::Compact));
    if (status_lbl_) status_lbl_->setText("Running " + name + "...");
    append_line("Tool -> ", name + "(" + args_s + ")");
  } else if (ev == QStringLiteral("assistant")) {
    last_assistant_text_ = obj.value(QStringLiteral("text")).toString();
    append_line("AI: ", last_assistant_text_);
    QJsonObject msg;
    msg[QStringLiteral("role")] = QStringLiteral("assistant");
    msg[QStringLiteral("content")] = last_assistant_text_;
    history_.append(msg);
  } else if (ev == QStringLiteral("error")) {
    append_line("Error: ", obj.value(QStringLiteral("error")).toString());
  }
}

void ChatPanel::on_proc_finished(int exit_code, QProcess::ExitStatus) {
  if (proc_) {
    on_proc_stdout();
    const QByteArray err_out = proc_->readAllStandardError().trimmed();
    if (exit_code != 0 && !err_out.isEmpty() && last_assistant_text_.isEmpty()) {
      append_line("Error: ", QString::fromUtf8(err_out));
    }
    proc_->deleteLater();
    proc_ = nullptr;
  }
  set_running_ui(false, "Idle");
}

}  // namespace meshx::gui
