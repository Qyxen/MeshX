// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/verify/openmc_verify.hpp"

#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "cad2dagmc/dagmc/h5m_writer.hpp"
#include "cad2dagmc/dagmc/materials.hpp"

namespace cad2dagmc::verify {
namespace {

struct TempDirGuard {
  std::filesystem::path dir;
  ~TempDirGuard() {
    if (!dir.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(dir, ec);
    }
  }
};

std::string lower_ascii(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool is_exec_file(const std::filesystem::path& p) {
  std::error_code ec;
  return !p.empty() && std::filesystem::is_regular_file(p, ec) && ::access(p.c_str(), X_OK) == 0;
}

bool probe_python_openmc(const std::filesystem::path& py) {
  if (!is_exec_file(py)) return false;
  const pid_t pid = ::fork();
  if (pid < 0) return false;
  if (pid == 0) {
    const int devnull = ::open("/dev/null", O_WRONLY);
    if (devnull >= 0) { ::dup2(devnull, STDOUT_FILENO); ::dup2(devnull, STDERR_FILENO); ::close(devnull); }
    std::string py_s = py.string();
    char* const argv[] = {const_cast<char*>(py_s.c_str()), const_cast<char*>("-c"),
                          const_cast<char*>("import openmc"), nullptr};
    ::execvp(py_s.c_str(), argv);
    _exit(127);
  }
  int status = 0;
  ::waitpid(pid, &status, 0);
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

Status run_python_script(const std::string& py_bin,
                         const std::filesystem::path& work_dir,
                         const std::filesystem::path& script_path,
                         const CancelToken& cancel,
                         std::string& out_log) {
  int pipefd[2]{-1, -1};
  if (::pipe(pipefd) != 0) return Status::err(ErrorCode::IoError, "Failed to create pipe for OpenMC");
  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(pipefd[0]); ::close(pipefd[1]);
    return Status::err(ErrorCode::IoError, "Failed to fork OpenMC Python process");
  }
  if (pid == 0) {
    ::close(pipefd[0]); ::dup2(pipefd[1], STDOUT_FILENO); ::dup2(pipefd[1], STDERR_FILENO); ::close(pipefd[1]);
    if (::chdir(work_dir.c_str()) != 0) _exit(127);
    std::string py_s = py_bin;
    std::string sc_s = script_path.filename().string();
    char* const argv[] = {const_cast<char*>(py_s.c_str()), const_cast<char*>(sc_s.c_str()), nullptr};
    ::execvp(py_s.c_str(), argv);
    _exit(127);
  }
  ::close(pipefd[1]);
  ::fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
  int status = 0;
  char buf[2048];
  auto drain = [&] {
    for (ssize_t n = 0; (n = ::read(pipefd[0], buf, sizeof(buf))) > 0;) {
      out_log.append(buf, static_cast<std::size_t>(n));
    }
  };
  while (true) {
    drain();
    if (cancel.is_cancelled()) {
      ::kill(pid, SIGTERM); ::waitpid(pid, &status, 0); drain(); ::close(pipefd[0]);
      return Status::err(ErrorCode::Cancelled, "OpenMC validation cancelled");
    }
    if (::waitpid(pid, &status, WNOHANG) != 0) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  drain();
  ::close(pipefd[0]);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    return Status::err(ErrorCode::InternalError, "OpenMC validation subprocess failed: " + out_log);
  }
  return Status::ok();
}

std::vector<std::string> split_pipe(const std::string& line) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (true) {
    const std::size_t pos = line.find('|', start);
    if (pos == std::string::npos) {
      parts.push_back(line.substr(start));
      break;
    }
    parts.push_back(line.substr(start, pos - start));
    start = pos + 1;
  }
  return parts;
}

}  // namespace

std::string find_openmc_python(std::string_view hint) {
  if (!hint.empty()) {
    const std::filesystem::path p{std::string(hint)};
    if (probe_python_openmc(p)) return p.string();
    return {};
  }
  if (const char* env = std::getenv("CAD2DAGMC_OPENMC_PYTHON")) {
    if (*env != '\0') {
      const std::filesystem::path p(env);
      if (probe_python_openmc(p)) return p.string();
      return {};
    }
  }
  auto check_env_dir = [](const std::filesystem::path& env_dir) -> std::string {
    const std::filesystem::path bin = env_dir / "bin";
    if (!is_exec_file(bin / "openmc")) return {};
    for (const char* py_name : {"python", "python3"}) {
      const std::filesystem::path py = bin / py_name;
      if (probe_python_openmc(py)) return py.string();
    }
    return {};
  };
  if (const char* conda_prefix = std::getenv("CONDA_PREFIX")) {
    if (auto found = check_env_dir(conda_prefix); !found.empty()) return found;
  }
  if (const char* path_env = std::getenv("PATH")) {
    std::stringstream ss(path_env);
    std::string dir;
    while (std::getline(ss, dir, ':')) {
      const std::filesystem::path d(dir);
      if (is_exec_file(d / "openmc")) {
        for (const char* py_name : {"python3", "python"}) {
          if (probe_python_openmc(d / py_name)) return (d / py_name).string();
        }
      }
    }
  }
  std::vector<std::filesystem::path> conda_roots = {"/opt/conda/envs", "/opt/miniforge3/envs"};
  if (const char* home = std::getenv("HOME")) {
    const std::filesystem::path h(home);
    for (const char* sub : {"miniforge3/envs", "mambaforge/envs", "miniconda3/envs",
                            "anaconda3/envs", ".conda/envs"}) {
      conda_roots.push_back(h / sub);
    }
  }
  for (const auto& root : conda_roots) {
    std::error_code ec;
    if (!std::filesystem::is_directory(root, ec)) continue;
    for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
      if (entry.is_directory(ec)) {
        if (auto found = check_env_dir(entry.path()); !found.empty()) return found;
      }
    }
  }
  for (const char* fallback : {"python3", "python"}) {
    if (const char* path_env = std::getenv("PATH")) {
      std::stringstream ss(path_env);
      std::string dir;
      while (std::getline(ss, dir, ':')) {
        if (probe_python_openmc(std::filesystem::path(dir) / fallback)) {
          return (std::filesystem::path(dir) / fallback).string();
        }
      }
    }
  }
  return {};
}

bool is_openmc_available(std::string_view hint) { return !find_openmc_python(hint).empty(); }

std::string build_openmc_validation_script(const std::string& h5m_filename,
                                           const std::string& result_filename,
                                           Vec3 inner_lo,
                                           Vec3 inner_hi,
                                           const OpenmcVerifyOptions& opts) {
  std::ostringstream py;
  py << std::setprecision(10);
  py << "import os, re, shutil, subprocess, sys\n"
     << "from pathlib import Path\n"
     << "import numpy as np\n"
     << "import openmc\n\n"
     << "h5m_path = Path(" << "\"" << h5m_filename << "\").resolve()\n"
     << "res_path = Path(" << "\"" << result_filename << "\").resolve()\n"
     << "openmc_exec = str(Path(sys.executable).parent / 'openmc')\n"
     << "if not os.path.exists(openmc_exec):\n"
     << "    openmc_exec = shutil.which('openmc') or 'openmc'\n\n"
     << "lines = [f'META|version|{getattr(openmc, \"__version__\", \"unknown\")}']\n"
     << "try:\n"
     << "    dag_univ = openmc.DAGMCUniverse(str(h5m_path), auto_geom_ids=True)\n"
     << "    mat_names = sorted({m for m in dag_univ.material_names if m and m.lower() != 'graveyard'})\n"
     << "    if not mat_names:\n"
     << "        mat_names = ['" << opts.dummy_material << "']\n"
     << "    groups = openmc.mgxs.EnergyGroups([0.0, 20.0e6])\n"
     << "    mgxs = openmc.MGXSLibrary(groups)\n"
     << "    mats_list = []\n"
     << "    mat_objs = {}\n"
     << "    for nm in mat_names:\n"
     << "        xs = openmc.XSdata(nm, groups)\n"
     << "        xs.order = 0\n"
     << "        if nm == 'cad2dagmc_comp':\n"
     << "            xs.set_total([1e-6])\n"
     << "            xs.set_absorption([0.0])\n"
     << "            xs.set_scatter_matrix(np.array([[[1e-6]]]))\n"
     << "        else:\n"
     << "            xs.set_total([0.05])\n"
     << "            xs.set_absorption([0.01])\n"
     << "            xs.set_scatter_matrix(np.array([[[0.04]]]))\n"
     << "        mgxs.add_xsdata(xs)\n"
     << "        m = openmc.Material(name=nm)\n"
     << "        m.add_macroscopic(nm)\n"
     << "        mats_list.append(m)\n"
     << "        mat_objs[nm] = m\n"
     << "    mgxs_path = Path('mgxs.h5').resolve()\n"
     << "    mgxs.export_to_hdf5(str(mgxs_path))\n"
     << "    mats = openmc.Materials(mats_list)\n"
     << "    mats.cross_sections = str(mgxs_path)\n"
     << "    geom = openmc.Geometry(dag_univ.bounded_universe())\n"
     << "    lo = (" << inner_lo.x << ", " << inner_lo.y << ", " << inner_lo.z << ")\n"
     << "    hi = (" << inner_hi.x << ", " << inner_hi.y << ", " << inner_hi.z << ")\n"
     << "    vol_mats = [m for nm, m in mat_objs.items() if nm != 'cad2dagmc_comp'] or mats_list\n"
     << "    vol_calc = openmc.VolumeCalculation(vol_mats, samples=" << std::max<std::size_t>(1000, opts.volume_samples)
     << ", lower_left=lo, upper_right=hi)\n"
     << "    vset = openmc.Settings()\n"
     << "    vset.energy_mode = 'multi-group'\n"
     << "    vset.run_mode = 'volume'\n"
     << "    vset.volume_calculations = [vol_calc]\n"
     << "    openmc.Model(geometry=geom, materials=mats, settings=vset).export_to_xml('.')\n"
     << "    openmc.calculate_volumes(cwd='.', openmc_exec=openmc_exec, output=False)\n"
     << "    vol_calc.load_results('volume_1.h5')\n"
     << "    for nm, m in mat_objs.items():\n"
     << "        if nm == 'cad2dagmc_comp' and m.id not in vol_calc.volumes:\n"
     << "            continue\n"
     << "        val = vol_calc.volumes[m.id]\n"
     << "        lines.append(f'VOL|{nm}|{float(val.nominal_value):.6g}|{float(val.std_dev):.6g}')\n";

  if (opts.run_transport && opts.particles > 0) {
    const std::size_t batches = 5;
    const std::size_t per_batch = std::max<std::size_t>(1, (opts.particles + batches - 1) / batches);
    const std::size_t total_sim = batches * per_batch;
    const std::size_t max_lost = std::min<std::size_t>(50, std::max<std::size_t>(10, total_sim));
    py << "    tset = openmc.Settings()\n"
       << "    tset.energy_mode = 'multi-group'\n"
       << "    tset.run_mode = 'fixed source'\n"
       << "    tset.batches = " << batches << "\n"
       << "    tset.particles = " << per_batch << "\n"
       << "    tset.max_lost_particles = " << max_lost << "\n"
       << "    tset.source = openmc.IndependentSource(\n"
       << "        space=openmc.stats.Box(lo, hi),\n"
       << "        angle=openmc.stats.Isotropic(),\n"
       << "        energy=openmc.stats.Discrete([1.0e6], [1.0]),\n"
       << "    )\n"
       << "    tset.export_to_xml('.')\n"
       << "    proc = subprocess.run([openmc_exec], capture_output=True, text=True)\n"
       << "    tlog = (proc.stdout or '') + '\\n' + (proc.stderr or '')\n"
       << "    lost_pts = []\n"
       << "    for ln in tlog.splitlines():\n"
       << "        if 'lost' in ln.lower():\n"
       << "            m = re.search(r'\\(([+-]?\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?),\\s*([+-]?\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?),\\s*([+-]?\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?)\\)', ln)\n"
       << "            if m:\n"
       << "                lost_pts.append((float(m.group(1)), float(m.group(2)), float(m.group(3)), ln.strip().replace('|', ';')))\n"
       << "    mlost = re.search(r'(\\d+)\\s+lost particles?', tlog, re.I)\n"
       << "    lost_cnt = len(lost_pts)\n"
       << "    if mlost:\n"
       << "        lost_cnt = max(lost_cnt, int(mlost.group(1)))\n"
       << "    if proc.returncode != 0 and lost_cnt == 0:\n"
       << "        tail = ' | '.join([l.strip() for l in tlog.splitlines() if l.strip()][-6:])\n"
       << "        lines.append('ERR|' + f'rc={proc.returncode}: {tail}'.replace('|', ';'))\n"
       << "    lines.append(f'TRANS|" << total_sim << "|{lost_cnt}')\n"
       << "    for x, y, z, msg in lost_pts[:50]:\n"
       << "        lines.append(f'LOST|{x}|{y}|{z}|{msg}')\n";
  } else {
    py << "    lines.append('TRANS|0|0')\n";
  }

  py << "except Exception as exc:\n"
     << "    lines.append('ERR|' + str(exc).replace('\\n', ' ').replace('|', ';'))\n"
     << "res_path.write_text('\\n'.join(lines) + '\\n', encoding='utf-8')\n";
  return py.str();
}

Status prepare_openmc_test_h5m(const DagmcModel& model,
                               std::string_view out_h5m_path,
                               const OpenmcVerifyOptions& opts,
                               Vec3& out_inner_lo,
                               Vec3& out_inner_hi) {
  FacetModel mesh = model.mesh;
  bool has_graveyard = false;
  BBox inner_box;

  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    auto& v = mesh.volumes[vi];
    const std::string low_mat = lower_ascii(v.material);
    const std::string low_name = lower_ascii(v.name);
    if (low_mat == "graveyard" || low_name == "graveyard") {
      has_graveyard = true;
      continue;
    }
    for (std::uint32_t si : v.surf_indices) {
      if (si >= mesh.surfaces.size()) continue;
      for (const auto& t : mesh.surfaces[si].tris) {
        inner_box.expand(mesh.nodes[t[0]]);
        inner_box.expand(mesh.nodes[t[1]]);
        inner_box.expand(mesh.nodes[t[2]]);
      }
    }
    if (opts.auto_dummy_materials &&
        (v.material.empty() || low_mat == "void" || low_mat == "vacuum")) {
      v.material = opts.dummy_material;
    }
  }
  if (inner_box.empty()) {
    for (const Vec3& p : mesh.nodes) inner_box.expand(p);
  }
  if (inner_box.empty()) {
    inner_box.lo = {-1.0, -1.0, -1.0};
    inner_box.hi = {1.0, 1.0, 1.0};
  }
  out_inner_lo = inner_box.lo;
  out_inner_hi = inner_box.hi;

  if (!has_graveyard && opts.auto_graveyard) {
    Status gst = add_graveyard(mesh, GraveyardOptions{0.20, 0.0, 5.0});
    if (gst.is_err()) return gst;
  }
  DagmcModel temp_dm = make_dagmc_model(std::move(mesh), model.provenance);
  // Assign a non-void dummy material to DAGMC's implicit complement via the
  // graveyard volume ("mat:<name>_comp") so OpenMC 0.15 multi-group transport
  // does not crash when particles traverse plasma/void cavities.
  for (std::uint32_t vi = 0; vi < temp_dm.mesh.volumes.size(); ++vi) {
    const std::string lm = lower_ascii(temp_dm.mesh.volumes[vi].material);
    const std::string ln = lower_ascii(temp_dm.mesh.volumes[vi].name);
    if (lm == "graveyard" || ln == "graveyard") {
      temp_dm.groups.push_back(DagmcGroup{
          static_cast<std::uint32_t>(temp_dm.groups.size() + 1),
          "mat:cad2dagmc_comp_comp", {vi}, {}});
      break;
    }
  }
  return write_h5m(temp_dm, out_h5m_path);
}

Result<OpenmcVerifyReport> verify_with_openmc(const DagmcModel& model,
                                              const OpenmcVerifyOptions& opts) {
  if (model.mesh.nodes.empty() || model.mesh.surfaces.empty()) {
    return Result<OpenmcVerifyReport>::err(ErrorCode::InvalidArgument,
                                           "No faceted DAGMC model to validate in OpenMC");
  }
  const std::string py_bin = find_openmc_python(opts.python_executable);
  if (py_bin.empty()) {
    OpenmcVerifyReport missing;
    missing.openmc_available = false;
    missing.text_report =
        "OpenMC Python environment not found.\n"
        "Install OpenMC in a Conda/Python environment and set CAD2DAGMC_OPENMC_PYTHON "
        "(or pass --openmc-python /path/to/python).";
    return Result<OpenmcVerifyReport>::err(ErrorCode::InternalError, missing.text_report);
  }

  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  TempDirGuard tmp{std::filesystem::temp_directory_path() /
                   ("cad2dagmc_openmc_" + std::to_string(::getpid()) + "_" + std::to_string(stamp))};
  std::error_code ec;
  std::filesystem::create_directories(tmp.dir, ec);
  if (ec) return Result<OpenmcVerifyReport>::err(ErrorCode::IoError, "Failed to create OpenMC temp dir");

  const std::filesystem::path h5m_path = tmp.dir / "test_model.h5m";
  const std::filesystem::path py_path = tmp.dir / "validate.py";
  const std::filesystem::path res_path = tmp.dir / "result.txt";

  Vec3 inner_lo{}, inner_hi{};
  if (Status pst = prepare_openmc_test_h5m(model, h5m_path.string(), opts, inner_lo, inner_hi);
      pst.is_err()) {
    return Result<OpenmcVerifyReport>::err(pst.error().code, pst.error().message);
  }

  {
    std::ofstream py_out(py_path);
    if (!py_out) return Result<OpenmcVerifyReport>::err(ErrorCode::IoError, "Failed to write OpenMC script");
    py_out << build_openmc_validation_script("test_model.h5m", "result.txt", inner_lo, inner_hi, opts);
  }

  OpenmcVerifyReport rep;
  rep.openmc_available = true;
  rep.python_used = py_bin;
  Status r_st = run_python_script(py_bin, tmp.dir, py_path, opts.cancel, rep.raw_log);
  if (r_st.is_err()) return Result<OpenmcVerifyReport>::err(r_st.error().code, r_st.error().message);

  std::ifstream rin(res_path);
  if (!rin) {
    return Result<OpenmcVerifyReport>::err(ErrorCode::IoError,
                                           "OpenMC validation produced no result file: " + rep.raw_log);
  }

  std::string line, run_err;
  while (std::getline(rin, line)) {
    const auto f = split_pipe(line);
    if (f.empty()) continue;
    if (f[0] == "META" && f.size() >= 3 && f[1] == "version") rep.openmc_version = f[2];
    else if (f[0] == "VOL" && f.size() >= 4) {
      OpenmcVolumeResult vr{f[1], std::stod(f[2]), std::stod(f[3])};
      if (vr.volume_cm3 <= 0.0) {
        rep.issues.push_back(VerifyIssue{
            Severity::Error, "openmc_zero_volume", 0, {},
            "OpenMC stochastic volume for material '" + vr.material + "' is 0 cm^3",
            "Check surface senses, orientation, or sample count"});
      }
      rep.volumes.push_back(std::move(vr));
    } else if (f[0] == "TRANS" && f.size() >= 3) {
      rep.particles_simulated = std::stoull(f[1]);
      rep.lost_particles = std::stoull(f[2]);
    } else if (f[0] == "LOST" && f.size() >= 5) {
      Vec3 pt{std::stod(f[1]), std::stod(f[2]), std::stod(f[3])};
      rep.lost_locations.push_back(OpenmcLostParticle{pt, f[4]});
      rep.issues.push_back(VerifyIssue{
          Severity::Error, "openmc_lost_particle", 0, pt, f[4],
          "Inspect geometry gaps, open edges, or overlapping surfaces near this point"});
    } else if (f[0] == "ERR" && f.size() >= 2) {
      run_err = f[1];
      rep.issues.push_back(VerifyIssue{
          Severity::Error, "openmc_error", 0, {}, run_err,
          "Check OpenMC console log for geometry or multi-group details"});
    }
  }

  rep.passed = run_err.empty() && rep.lost_particles == 0 && !rep.volumes.empty();
  for (const auto& iss : rep.issues) {
    if (iss.severity == Severity::Error) { rep.passed = false; break; }
  }

  std::ostringstream txt;
  txt << "OpenMC Neutronics Validation: " << (rep.passed ? "PASSED" : "FAILED")
      << " (OpenMC " << (rep.openmc_version.empty() ? "unknown" : rep.openmc_version) << ")\n"
      << "  Python: " << rep.python_used << "\n"
      << "  Particles: " << rep.particles_simulated << "  Lost: " << rep.lost_particles << "\n";
  for (const auto& v : rep.volumes) {
    txt << "  Material '" << v.material << "': " << std::fixed << std::setprecision(3)
        << v.volume_cm3 << " +/- " << v.uncertainty_cm3 << " cm^3\n";
  }
  for (const auto& iss : rep.issues) {
    txt << "  [error] " << iss.code << ": " << iss.message << "\n";
  }
  rep.text_report = txt.str();
  return Result<OpenmcVerifyReport>::ok(std::move(rep));
}

}  // namespace cad2dagmc::verify
