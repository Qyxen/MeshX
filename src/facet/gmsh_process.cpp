// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/facet/gmsh_facet.hpp"

#include <fcntl.h>
#ifdef __linux__
#include <pty.h>
#include <termios.h>
#endif
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace meshx {
namespace {

bool is_executable_file(const std::filesystem::path& p) {
  std::error_code ec;
  return !p.empty() && std::filesystem::is_regular_file(p, ec) &&
         ::access(p.c_str(), X_OK) == 0;
}

std::string find_conda_gmsh() {
  std::vector<std::filesystem::path> roots = {"/opt/conda/envs", "/opt/miniforge3/envs"};
  if (const char* home = std::getenv("HOME")) {
    const std::filesystem::path h(home);
    for (const char* sub : {"miniforge3/envs", "mambaforge/envs", "miniconda3/envs",
                            "anaconda3/envs", ".conda/envs"}) {
      roots.push_back(h / sub);
    }
  }
  std::error_code ec;
  for (const auto& root : roots) {
    if (!std::filesystem::is_directory(root, ec)) continue;
    const std::filesystem::path meshx_cand = root / "meshx" / "bin" / "gmsh";
    if (is_executable_file(meshx_cand)) return meshx_cand.string();
  }
  for (const auto& root : roots) {
    if (!std::filesystem::is_directory(root, ec)) continue;
    for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
      if (!entry.is_directory(ec)) continue;
      const std::filesystem::path cand = entry.path() / "bin" / "gmsh";
      if (is_executable_file(cand)) return cand.string();
    }
  }
  return {};
}

std::string trim_ws(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
  return std::string(s);
}

// Parse Gmsh verbosity-3 progress lines into normalized [0, 1] fraction + readable step text.
bool parse_gmsh_progress_line(std::string_view line,
                              bool volume_tets,
                              double& out_frac,
                              std::string& out_desc) {
  const auto p = line.find("Info    :");
  if (p == std::string_view::npos) return false;
  std::string msg = trim_ws(line.substr(p + 9));
  if (msg.empty()) return false;
  double lo = 0.0, hi = 0.05;
  int pct = -1;
  if (msg.size() >= 6 && msg[0] == '[' && msg[4] == '%' && msg[5] == ']') {
    pct = std::atoi(msg.substr(1, 3).data());
    msg = trim_ws(msg.substr(6));
  }
  if (msg.find("Meshing 1D") != std::string::npos || msg.find("Meshing curve") != std::string::npos) {
    lo = 0.02; hi = 0.12;
  } else if (msg.find("Meshing 2D") != std::string::npos || msg.find("Meshing surface") != std::string::npos) {
    lo = 0.12; hi = volume_tets ? 0.45 : 0.95;
  } else if (msg.find("Meshing 3D") != std::string::npos || msg.find("Meshing volume") != std::string::npos) {
    lo = 0.45; hi = 0.85;
  } else if (msg.find("Optimiz") != std::string::npos || msg.find("Smooth") != std::string::npos) {
    lo = 0.85; hi = 0.98;
  } else if (msg.find("Writing") != std::string::npos || msg.find("Done meshing 3D") != std::string::npos) {
    lo = 0.98; hi = 1.0;
  } else {
    return false;
  }
  const double sub = (pct >= 0) ? (std::clamp(pct, 0, 100) / 100.0) : 0.0;
  out_frac = lo + (hi - lo) * sub;
  out_desc = std::move(msg);
  return true;
}

std::string summarize_gmsh_errors(const std::string& log) {
  std::istringstream iss(log);
  std::string line, filtered;
  while (std::getline(iss, line)) {
    if (line.rfind("Info    :", 0) == 0) continue;
    filtered += line + '\n';
  }
  return filtered.empty() ? log : filtered;
}

}  // namespace

std::string find_gmsh_executable(std::string_view preferred_dir) {
  if (const char* env_bin = std::getenv("MESHX_GMSH_BIN")) {
    if (is_executable_file(env_bin)) return env_bin;
  }
  if (!preferred_dir.empty()) {
    const std::filesystem::path p = std::filesystem::path(preferred_dir) / "gmsh";
    if (is_executable_file(p)) return p.string();
  }
  auto is_sys_dir = [](std::string_view d) {
    return d == "/usr/bin" || d == "/bin" || d == "/usr/local/bin";
  };
  if (const char* path_env = std::getenv("PATH")) {
    std::stringstream ss(path_env);
    std::string dir;
    while (std::getline(ss, dir, ':')) {
      if (dir.empty() || is_sys_dir(dir)) continue;
      const std::filesystem::path p = std::filesystem::path(dir) / "gmsh";
      if (is_executable_file(p)) return p.string();
    }
  }
  if (const std::string conda_bin = find_conda_gmsh(); !conda_bin.empty()) {
    return conda_bin;
  }
  for (const char* candidate : {"/usr/bin/gmsh", "/usr/local/bin/gmsh"}) {
    if (is_executable_file(candidate)) return candidate;
  }
  return {};
}

bool is_gmsh_available(std::string_view preferred_dir) {
  return !find_gmsh_executable(preferred_dir).empty();
}

namespace detail {

int resolve_gmsh_timeout_sec(int spec_timeout_sec) {
  if (const char* raw = std::getenv("MESHX_GMSH_TIMEOUT_SEC")) {
    char* end = nullptr;
    const long v = std::strtol(raw, &end, 10);
    if (end != raw && *end == '\0' && v >= 0) {
      return static_cast<int>(std::clamp(v, 0L, 86400L));
    }
  }
  return spec_timeout_sec;
}

Status run_gmsh_process(const std::string& gmsh_bin,
                        const std::filesystem::path& work_dir,
                        const std::filesystem::path& geo_path,
                        int num_threads,
                        const CancelToken& cancel,
                        std::string& out_log,
                        const ProgressSink& progress,
                        double progress_lo,
                        double progress_hi,
                        std::string_view stage_label,
                        bool volume_tets,
                        int timeout_sec) {
  const int eff_timeout = resolve_gmsh_timeout_sec(timeout_sec);
  int read_fd = -1, write_fd = -1;
  bool using_pty = false;
#ifdef __linux__
  if (::openpty(&read_fd, &write_fd, nullptr, nullptr, nullptr) == 0) {
    termios tio{};
    if (::tcgetattr(write_fd, &tio) == 0) {
      ::cfmakeraw(&tio);
      ::tcsetattr(write_fd, TCSANOW, &tio);
    }
    using_pty = true;
  } else
#endif
  {
    int pipefd[2]{-1, -1};
    if (::pipe(pipefd) != 0) {
      return Status::err(ErrorCode::FacetingError, "Failed to create pipe for gmsh");
    }
    read_fd = pipefd[0];
    write_fd = pipefd[1];
  }
  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(read_fd);
    ::close(write_fd);
    return Status::err(ErrorCode::FacetingError, "Failed to fork gmsh process");
  }
  if (pid == 0) {
    ::close(read_fd);
    if (using_pty) ::setsid();
    ::dup2(write_fd, STDOUT_FILENO);
    ::dup2(write_fd, STDERR_FILENO);
    ::close(write_fd);
    if (::chdir(work_dir.c_str()) != 0) _exit(127);

    // Prepend gmsh's own bin dir so #!/usr/bin/env python wrapper scripts resolve their env python.
    const std::string bin_dir = std::filesystem::path(gmsh_bin).parent_path().string();
    if (!bin_dir.empty()) {
      const char* cur_path = std::getenv("PATH");
      const std::string new_path =
          (cur_path && *cur_path) ? (bin_dir + ":" + std::string(cur_path)) : bin_dir;
      ::setenv("PATH", new_path.c_str(), 1);
    }

    std::string geo_name = geo_path.filename().string();
    std::string nt_str = std::to_string(std::max(1, num_threads));
    char* const argv[] = {
        const_cast<char*>(gmsh_bin.c_str()), const_cast<char*>(geo_name.c_str()),
        const_cast<char*>("-nt"), const_cast<char*>(nt_str.c_str()),
        const_cast<char*>("-v"), const_cast<char*>("3"),
        const_cast<char*>("-nopopup"), const_cast<char*>("-"), nullptr};
    ::execvp(gmsh_bin.c_str(), argv);
    _exit(127);
  }
  ::close(write_fd);
  ::fcntl(read_fd, F_SETFL, O_NONBLOCK);
  int status = 0;
  char buf[2048];
  std::string line_buf, last_info;
  double last_prog = progress_lo;
  const auto t_start = std::chrono::steady_clock::now();
  auto last_activity = t_start;
  auto last_emit = t_start - std::chrono::seconds(1);
  if (progress) report_progress(progress, progress_lo, std::string(stage_label) + "...");
  auto drain_fd = [&] {
    for (ssize_t n = 0; (n = ::read(read_fd, buf, sizeof(buf))) > 0;) {
      last_activity = std::chrono::steady_clock::now();
      out_log.append(buf, static_cast<std::size_t>(n));
      line_buf.append(buf, static_cast<std::size_t>(n));
      for (std::size_t pos = 0; (pos = line_buf.find('\n')) != std::string::npos;) {
        std::string line = line_buf.substr(0, pos);
        line_buf.erase(0, pos + 1);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) last_info = line;
        double frac = 0.0;
        std::string desc;
        if (progress && parse_gmsh_progress_line(line, volume_tets, frac, desc)) {
          const double mapped = std::clamp(progress_lo + (progress_hi - progress_lo) * frac, 0.0, 0.99);
          const auto now = std::chrono::steady_clock::now();
          if (mapped >= last_prog + 0.01 || now - last_emit >= std::chrono::milliseconds(150)) {
            last_prog = std::max(last_prog, mapped);
            last_emit = now;
            report_progress(progress, last_prog, std::string(stage_label) + ": " + desc);
          }
        }
      }
    }
  };
  auto terminate_child = [&] {
    ::kill(pid, SIGTERM);
    for (int i = 0; i < 12; ++i) {
      if (::waitpid(pid, &status, WNOHANG) != 0) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (::waitpid(pid, &status, WNOHANG) == 0) {
      ::kill(using_pty ? -pid : pid, SIGKILL);
      ::waitpid(pid, &status, 0);
    }
    drain_fd();
    ::close(read_fd);
  };
  while (true) {
    drain_fd();
    if (cancel.is_cancelled()) {
      terminate_child();
      return Status::err(ErrorCode::Cancelled, "Gmsh meshing cancelled");
    }
    if (eff_timeout > 0 &&
        std::chrono::steady_clock::now() - last_activity >= std::chrono::seconds(eff_timeout)) {
      terminate_child();
      const std::string detail = last_info.empty() ? summarize_gmsh_errors(out_log) : last_info;
      return Status::err(ErrorCode::FacetingError,
                         "Gmsh meshing timed out after " + std::to_string(eff_timeout) +
                             "s with no output (" + detail + ")");
    }
    if (::waitpid(pid, &status, WNOHANG) != 0) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
  }
  drain_fd();
  ::close(read_fd);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    return Status::err(ErrorCode::FacetingError,
                       "Gmsh exited with error: " + summarize_gmsh_errors(out_log));
  }
  return Status::ok();
}

}  // namespace detail
}  // namespace meshx
