// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QCheckBox>
#include <QDialog>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QString>

#include "meshx/gui/ui_components.hpp"

namespace meshx::gui {

struct CondaEnvInstallSpec {
  QString conda_exe;
  QString env_name = QStringLiteral("meshx");
  bool opt_paramak = false;
  bool opt_openmc = false;
  bool opt_parastell = false;
  bool opt_build123d = false;
  bool opt_viz = false;
};

// Locate mamba, micromamba, or conda executable on PATH or standard Conda roots.
QString find_conda_executable();

// Derive expected Python path for a given Conda executable and environment name.
QString expected_conda_env_python(const QString& conda_exe, const QString& env_name);

// Build a deterministic /bin/sh command that creates/updates the runtime Conda env.
QString build_conda_install_script(const CondaEnvInstallSpec& spec);

// Interactive dialog for creating a MeshX runtime Conda environment with required
// core dependencies (Python, NumPy, Gmsh w/ Netgen, CadQuery) and optional toolkits.
class CondaEnvDialog : public QDialog {
  Q_OBJECT
 public:
  explicit CondaEnvDialog(QWidget* parent = nullptr);
  ~CondaEnvDialog() override;

  QString created_python_path() const { return created_python_; }
  CondaEnvInstallSpec current_spec() const;

 signals:
  void environment_ready(const QString& python_path);

 private slots:
  void on_start_install();
  void on_cancel_or_close();
  void on_process_output();
  void on_process_finished(int exit_code, QProcess::ExitStatus exit_status);

 private:
  void refresh_status();
  void set_running_ui(bool running);

  QLineEdit* conda_edit_ = nullptr;
  QLineEdit* env_name_edit_ = nullptr;
  QCheckBox* cb_paramak_ = nullptr;
  QCheckBox* cb_openmc_ = nullptr;
  QCheckBox* cb_parastell_ = nullptr;
  QCheckBox* cb_build123d_ = nullptr;
  QCheckBox* cb_viz_ = nullptr;
  Badge* status_badge_ = nullptr;
  QLabel* target_lbl_ = nullptr;
  QPlainTextEdit* log_view_ = nullptr;
  QPushButton* btn_install_ = nullptr;
  QPushButton* btn_cancel_ = nullptr;
  QProcess* proc_ = nullptr;
  QString created_python_;
  bool cancelled_ = false;
};

}  // namespace meshx::gui
