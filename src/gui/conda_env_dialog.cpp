// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/conda_env_dialog.hpp"

#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QVBoxLayout>

#include <filesystem>

namespace meshx::gui {
namespace {

bool is_exec_file(const QString& path) {
  if (path.isEmpty()) return false;
  const QFileInfo fi(path);
  return fi.exists() && fi.isFile() && fi.isExecutable();
}

QString sh_quote(const QString& s) {
  QString out = s;
  out.replace('\'', QStringLiteral("'\"'\"'"));
  return QStringLiteral("'") + out + QStringLiteral("'");
}

QString conda_base_root(const QString& conda_exe) {
  if (conda_exe.trimmed().isEmpty()) return {};
  const std::filesystem::path p(conda_exe.trimmed().toStdString());
  const std::filesystem::path parent = p.parent_path();
  const std::string leaf = parent.filename().string();
  if (leaf == "bin" || leaf == "condabin") {
    return QString::fromStdString(parent.parent_path().lexically_normal().string());
  }
  return {};
}

}  // namespace

QString find_conda_executable() {
  for (const char* env_var : {"MAMBA_EXE", "CONDA_EXE"}) {
    const QString v = qEnvironmentVariable(env_var).trimmed();
    if (is_exec_file(v)) return v;
  }
  const QString path_env = qEnvironmentVariable("PATH");
  const QStringList path_dirs = path_env.split(':', Qt::SkipEmptyParts);
  const QStringList names = {QStringLiteral("mamba"), QStringLiteral("micromamba"), QStringLiteral("conda")};
  for (const QString& name : names) {
    for (const QString& dir : path_dirs) {
      const QString cand = QDir(dir).filePath(name);
      if (is_exec_file(cand)) return cand;
    }
  }
  QStringList roots = {QStringLiteral("/opt/miniforge3"), QStringLiteral("/opt/conda")};
  const QString home = QDir::homePath();
  for (const char* sub : {"miniforge3", "mambaforge", "miniconda3", "anaconda3"}) {
    roots.append(QDir(home).filePath(QString::fromLatin1(sub)));
  }
  for (const QString& root : roots) {
    for (const char* bin_dir : {"bin", "condabin"}) {
      for (const QString& name : names) {
        const QString cand = QDir(QDir(root).filePath(QString::fromLatin1(bin_dir))).filePath(name);
        if (is_exec_file(cand)) return cand;
      }
    }
  }
  return {};
}

QString expected_conda_env_python(const QString& conda_exe, const QString& env_name) {
  const QString root = conda_base_root(conda_exe);
  if (root.isEmpty() || env_name.trimmed().isEmpty()) return {};
  return QDir(root).filePath(QStringLiteral("envs/%1/bin/python").arg(env_name.trimmed()));
}

QString build_conda_install_script(const CondaEnvInstallSpec& spec) {
  QStringList conda_pkgs = {QStringLiteral("python=3.11"), QStringLiteral("numpy"), QStringLiteral("cadquery")};
  if (spec.opt_openmc || spec.opt_parastell) {
    conda_pkgs << QStringLiteral("moab>=5.6.0,<5.7.0a0");
  }
  if (spec.opt_openmc) {
    conda_pkgs << QStringLiteral("openmc") << QStringLiteral("dagmc");
  }
  if (spec.opt_parastell) {
    conda_pkgs << QStringLiteral("netcdf4") << QStringLiteral("cython")
               << QStringLiteral("setuptools") << QStringLiteral("cxx-compiler")
               << QStringLiteral("git");
  }
  if (spec.opt_viz) {
    conda_pkgs << QStringLiteral("pyvista") << QStringLiteral("meshio")
               << QStringLiteral("scipy") << QStringLiteral("matplotlib");
  }

  QStringList pip_pkgs = {QStringLiteral("gmsh")};
  if (spec.opt_paramak) pip_pkgs << QStringLiteral("paramak");
  if (spec.opt_build123d) pip_pkgs << QStringLiteral("build123d");
  if (spec.opt_parastell) pip_pkgs << QStringLiteral("stellarmesh");

  const QString q_conda = sh_quote(spec.conda_exe);
  const QString q_env = sh_quote(spec.env_name.trimmed());
  const QString expected_py = expected_conda_env_python(spec.conda_exe, spec.env_name);
  const QString base_name = QFileInfo(spec.conda_exe).fileName();
  const bool is_micromamba = (base_name == QLatin1String("micromamba"));
  const QString prefix_dir = QFileInfo(expected_py).dir().absoluteFilePath("..");

  QString s = QStringLiteral("set -e\nCONDA_BIN=") + q_conda + QStringLiteral("\n");
  if (is_micromamba) {
    s += QStringLiteral("echo '==> Creating/updating environment via micromamba...'\n") +
         QStringLiteral("\"$CONDA_BIN\" create -y -p ") + sh_quote(prefix_dir) +
         QStringLiteral(" -c conda-forge ") + conda_pkgs.join(' ') + QStringLiteral("\n");
  } else {
    s += QStringLiteral("if [ -d ") + sh_quote(prefix_dir) + QStringLiteral(" ]; then\n") +
         QStringLiteral("  echo '==> Updating existing Conda environment...'\n") +
         QStringLiteral("  \"$CONDA_BIN\" install -y -n ") + q_env +
         QStringLiteral(" -c conda-forge ") + conda_pkgs.join(' ') + QStringLiteral("\n") +
         QStringLiteral("else\n") +
         QStringLiteral("  echo '==> Creating Conda environment...'\n") +
         QStringLiteral("  \"$CONDA_BIN\" create -y -n ") + q_env +
         QStringLiteral(" -c conda-forge ") + conda_pkgs.join(' ') + QStringLiteral("\n") +
         QStringLiteral("fi\n");
  }
  s += QStringLiteral("ENV_PY=") + sh_quote(expected_py) + QStringLiteral("\n") +
       QStringLiteral("ENV_BIN=$(dirname \"$ENV_PY\")\n") +
       QStringLiteral("export PATH=\"$ENV_BIN:$PATH\"\n") +
       QStringLiteral("echo '==> Installing pip packages (") + pip_pkgs.join(", ") + QStringLiteral(")...'\n") +
       QStringLiteral("\"$ENV_PY\" -m pip install --upgrade ") + pip_pkgs.join(' ') + QStringLiteral("\n");

  if (spec.opt_parastell) {
    s += QStringLiteral(
        "if ! \"$ENV_PY\" -c 'from pymoab import core' 2>/dev/null; then\n"
        "  echo '==> Building PyMOAB against Conda MOAB...'\n"
        "  MOAB_TMP=$(mktemp -d)\n"
        "  git clone --depth 1 --branch 5.6.0 https://bitbucket.org/fathomteam/moab.git \"$MOAB_TMP/moab-src\"\n"
        "  mkdir -p \"$MOAB_TMP/build\"\n"
        "  cp -r \"$MOAB_TMP/moab-src/pymoab\" \"$MOAB_TMP/build/pymoab\"\n"
        "  ENV_PREFIX=$(dirname \"$ENV_BIN\")\n"
        "  cat > \"$MOAB_TMP/build/setup.py\" <<PYEOF\n"
        "import glob, os, numpy as np\n"
        "from setuptools import setup, Extension\n"
        "from Cython.Build import cythonize\n"
        "p = os.environ['ENV_PREFIX']\n"
        "s = os.environ['MOAB_TMP'] + '/moab-src/src'\n"
        "inc = [f'{p}/include', s, f'{s}/moab', np.get_include(), os.environ['MOAB_TMP'] + '/build']\n"
        "exts = [Extension(f'pymoab.{os.path.splitext(os.path.basename(x))[0]}', [x], language='c++', "
        "include_dirs=inc, library_dirs=[f'{p}/lib'], runtime_library_dirs=[f'{p}/lib'], libraries=['MOAB'], "
        "define_macros=[('NPY_NO_DEPRECATED_API', 'NPY_1_7_API_VERSION')]) "
        "for x in sorted(glob.glob(os.environ['MOAB_TMP'] + '/build/pymoab/*.pyx'))]\n"
        "setup(name='pymoab', version='5.6.0', packages=['pymoab'], ext_modules=cythonize(exts, "
        "include_path=[os.environ['MOAB_TMP'] + '/build/pymoab'], compiler_directives={'language_level': '3'}))\n"
        "PYEOF\n"
        "  ENV_PREFIX=\"$ENV_PREFIX\" MOAB_TMP=\"$MOAB_TMP\" \"$ENV_PY\" -m pip install --no-deps --no-build-isolation \"$MOAB_TMP/build\"\n"
        "  \"$ENV_PY\" -c \"import glob, os, sysconfig; p='$ENV_PREFIX'; "
        "c=os.path.join(sysconfig.get_path('platlib'),'pymoab','core'); "
        "os.makedirs(c+'/include',exist_ok=True); os.makedirs(c+'/lib',exist_ok=True); "
        "[os.symlink(x,c+'/include/'+os.path.basename(x)) for x in glob.glob(p+'/include/*moab*')+glob.glob(p+'/include/MB*') if not os.path.exists(c+'/include/'+os.path.basename(x))]; "
        "[os.symlink(x,c+'/lib/'+os.path.basename(x)) for x in glob.glob(p+'/lib/libMOAB*') if not os.path.exists(c+'/lib/'+os.path.basename(x))]\"\n"
        "  rm -rf \"$MOAB_TMP\"\n"
        "fi\n"
        "echo '==> Installing ParaStell...'\n"
        "\"$ENV_PY\" -m pip install --no-deps git+https://github.com/svalinn/parastell.git\n");
  }

  s += QStringLiteral("echo \"MESHX_ENV_READY|$ENV_PY\"\n");
  return s;
}

CondaEnvDialog::CondaEnvDialog(QWidget* parent) : QDialog(parent) {
  setWindowTitle("MeshX — Conda Environment Setup");
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(10, 10, 10, 10);
  root->setSpacing(8);

  auto* cfg_form = make_compact_form_layout();
  cfg_form->setVerticalSpacing(6);
  auto* conda_row = new QHBoxLayout();
  conda_edit_ = new QLineEdit(find_conda_executable(), this);
  conda_edit_->setPlaceholderText("Path to conda, mamba, or micromamba executable");
  auto* btn_browse = new QPushButton("Browse...", this);
  conda_row->addWidget(conda_edit_, 1);
  conda_row->addWidget(btn_browse);

  env_name_edit_ = new QLineEdit(QStringLiteral("meshx"), this);
  env_name_edit_->setPlaceholderText("e.g. meshx");
  status_badge_ = new Badge("Checking", "muted", this);
  target_lbl_ = new QLabel(this);
  target_lbl_->setObjectName("TargetPythonLabel");
  target_lbl_->setProperty("role", "muted");
  target_lbl_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  target_lbl_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  target_lbl_->setMinimumHeight(target_lbl_->fontMetrics().height() + 4);

  cfg_form->addRow("Conda / Mamba:", conda_row);
  cfg_form->addRow("Environment Name:", env_name_edit_);
  cfg_form->addRow("Status:", status_badge_);
  cfg_form->addRow("Target Python:", target_lbl_);
  root->addLayout(cfg_form);

  auto* pkg_box = new QGroupBox("Packages", this);
  auto* pkg_lay = new QVBoxLayout(pkg_box);
  pkg_lay->setContentsMargins(8, 8, 8, 8);
  pkg_lay->setSpacing(4);

  auto add_req = [&](const QString& label) {
    auto* cb = new QCheckBox(label + "  [Required]", pkg_box);
    cb->setChecked(true);
    cb->setEnabled(false);
    pkg_lay->addWidget(cb);
  };
  add_req("Python 3.11 + NumPy");
  add_req("Gmsh (pip wheel with Netgen && OpenMP — fast 2D && Frontal 3D)");
  add_req("CadQuery (STEP/Python CAD runtime)");

  cb_paramak_ = new QCheckBox("Paramak (parametric tokamak CAD models)", pkg_box);
  cb_openmc_ = new QCheckBox("OpenMC + DAGMC + MOAB (Monte Carlo verification)", pkg_box);
  cb_parastell_ = new QCheckBox("ParaStell + Stellarmesh + PyMOAB (stellarator VMEC CAD)", pkg_box);
  cb_build123d_ = new QCheckBox("build123d (Python B-Rep CAD)", pkg_box);
  cb_viz_ = new QCheckBox("PyVista + Meshio + SciPy + Matplotlib (post-processing)", pkg_box);
  for (auto* cb : {cb_paramak_, cb_openmc_, cb_parastell_, cb_build123d_, cb_viz_}) {
    pkg_lay->addWidget(cb);
  }
  root->addWidget(pkg_box);

  log_view_ = new QPlainTextEdit(this);
  log_view_->setReadOnly(true);
  log_view_->setPlaceholderText("Installation progress and output will stream here...");
  root->addWidget(log_view_, 1);

  auto* btn_row = new QHBoxLayout();
  btn_row->addStretch();
  btn_cancel_ = new QPushButton("Close", this);
  btn_install_ = new QPushButton("Create / Update Environment", this);
  btn_install_->setProperty("primary", true);
  btn_row->addWidget(btn_cancel_);
  btn_row->addWidget(btn_install_);
  root->addLayout(btn_row);

  connect(btn_browse, &QPushButton::clicked, this, [this] {
    const QString p = QFileDialog::getOpenFileName(this, "Select conda / mamba Executable");
    if (!p.isEmpty()) conda_edit_->setText(p);
  });
  connect(conda_edit_, &QLineEdit::textChanged, this, [this] { refresh_status(); });
  connect(env_name_edit_, &QLineEdit::textChanged, this, [this] { refresh_status(); });
  connect(btn_install_, &QPushButton::clicked, this, &CondaEnvDialog::on_start_install);
  connect(btn_cancel_, &QPushButton::clicked, this, &CondaEnvDialog::on_cancel_or_close);

  center_compact_dialog(*this, parent, 600, 520);
  refresh_status();
}

CondaEnvDialog::~CondaEnvDialog() {
  if (proc_ && proc_->state() != QProcess::NotRunning) {
    proc_->disconnect(this);
    proc_->terminate();
    if (!proc_->waitForFinished(1500)) proc_->kill();
    proc_->waitForFinished(1500);
  }
}

CondaEnvInstallSpec CondaEnvDialog::current_spec() const {
  CondaEnvInstallSpec s;
  s.conda_exe = conda_edit_->text().trimmed();
  s.env_name = env_name_edit_->text().trimmed();
  s.opt_paramak = cb_paramak_->isChecked();
  s.opt_openmc = cb_openmc_->isChecked();
  s.opt_parastell = cb_parastell_->isChecked();
  s.opt_build123d = cb_build123d_->isChecked();
  s.opt_viz = cb_viz_->isChecked();
  return s;
}

void CondaEnvDialog::refresh_status() {
  const QString conda_exe = conda_edit_->text().trimmed();
  const QString env_name = env_name_edit_->text().trimmed();
  static const QRegularExpression kNameRe(QStringLiteral("^[A-Za-z0-9_.-]+$"));
  const bool conda_ok = is_exec_file(conda_exe);
  const bool name_ok = kNameRe.match(env_name).hasMatch();
  const QString target_py = expected_conda_env_python(conda_exe, env_name);
  const QString shown_py = target_py.isEmpty() ? QStringLiteral("—") : target_py;
  target_lbl_->setText(shown_py);
  target_lbl_->setToolTip(target_py);

  if (!conda_ok) {
    status_badge_->set_status("Conda / Mamba not found", "warn");
    target_lbl_->setText("Install Miniforge / Miniconda or browse to conda/mamba.");
    target_lbl_->setToolTip(target_lbl_->text());
  } else if (!name_ok) {
    status_badge_->set_status("Invalid environment name", "error");
  } else if (is_exec_file(target_py)) {
    status_badge_->set_status("Existing env (will update)", "info");
  } else {
    status_badge_->set_status("Ready to create", "pass");
  }
  btn_install_->setEnabled(conda_ok && name_ok && (!proc_ || proc_->state() == QProcess::NotRunning));
}

void CondaEnvDialog::set_running_ui(bool running) {
  conda_edit_->setEnabled(!running);
  env_name_edit_->setEnabled(!running);
  for (auto* cb : {cb_paramak_, cb_openmc_, cb_parastell_, cb_build123d_, cb_viz_}) {
    cb->setEnabled(!running);
  }
  btn_install_->setEnabled(!running);
  btn_cancel_->setText(running ? QStringLiteral("Cancel Install") : QStringLiteral("Close"));
}

void CondaEnvDialog::on_start_install() {
  if (proc_ && proc_->state() != QProcess::NotRunning) return;
  const CondaEnvInstallSpec spec = current_spec();
  if (!is_exec_file(spec.conda_exe)) return;

  cancelled_ = false;
  created_python_.clear();
  log_view_->clear();
  status_badge_->set_status("Installing...", "info");
  set_running_ui(true);

  if (!proc_) {
    proc_ = new QProcess(this);
    proc_->setProcessChannelMode(QProcess::MergedChannels);
    connect(proc_, &QProcess::readyReadStandardOutput, this, &CondaEnvDialog::on_process_output);
    connect(proc_, &QProcess::finished, this, &CondaEnvDialog::on_process_finished);
  }
  const QString script = build_conda_install_script(spec);
  log_view_->appendPlainText("==> Running via " + spec.conda_exe + "\n");
  proc_->start(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), script});
}

void CondaEnvDialog::on_cancel_or_close() {
  if (proc_ && proc_->state() != QProcess::NotRunning) {
    cancelled_ = true;
    status_badge_->set_status("Cancelling...", "warn");
    proc_->terminate();
    if (!proc_->waitForFinished(1500)) proc_->kill();
    return;
  }
  reject();
}

void CondaEnvDialog::on_process_output() {
  if (!proc_) return;
  const QString chunk = QString::fromUtf8(proc_->readAllStandardOutput());
  for (const QString& line : chunk.split('\n')) {
    if (line.startsWith(QLatin1String("MESHX_ENV_READY|"))) {
      created_python_ = line.mid(16).trimmed();
    }
  }
  log_view_->appendPlainText(chunk.trimmed());
}

void CondaEnvDialog::on_process_finished(int exit_code, QProcess::ExitStatus exit_status) {
  on_process_output();
  set_running_ui(false);
  if (cancelled_) {
    status_badge_->set_status("Cancelled", "warn");
    return;
  }
  if (exit_status == QProcess::NormalExit && exit_code == 0) {
    if (created_python_.isEmpty()) {
      created_python_ = expected_conda_env_python(conda_edit_->text().trimmed(),
                                                  env_name_edit_->text().trimmed());
    }
    status_badge_->set_status("Environment ready", "pass");
    emit environment_ready(created_python_);
    if (!qApp->platformName().contains("offscreen")) {
      QMessageBox::information(
          this, "Environment Ready",
          QString("MeshX Python environment is configured:\n%1").arg(created_python_));
    }
    accept();
    return;
  }
  status_badge_->set_status("Install failed", "error");
  btn_install_->setEnabled(true);
}

}  // namespace meshx::gui
