// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/facet/gmsh_facet.hpp"

#include <fcntl.h>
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

}  // namespace

std::string find_gmsh_executable(std::string_view preferred_dir) {
  if (const char* env_bin = std::getenv("MESHX_GMSH_BIN")) {
    if (is_executable_file(env_bin)) return env_bin;
  }
  if (!preferred_dir.empty()) {
    const std::filesystem::path p = std::filesystem::path(preferred_dir) / "gmsh";
    if (is_executable_file(p)) return p.string();
  }
  if (const char* path_env = std::getenv("PATH")) {
    std::stringstream ss(path_env);
    std::string dir;
    while (std::getline(ss, dir, ':')) {
      if (dir.empty()) continue;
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

Status run_gmsh_process(const std::string& gmsh_bin,
                        const std::filesystem::path& work_dir,
                        const std::filesystem::path& geo_path,
                        int num_threads,
                        const CancelToken& cancel,
                        std::string& out_log) {
  int pipefd[2]{-1, -1};
  if (::pipe(pipefd) != 0) {
    return Status::err(ErrorCode::FacetingError, "Failed to create pipe for gmsh");
  }
  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(pipefd[0]);
    ::close(pipefd[1]);
    return Status::err(ErrorCode::FacetingError, "Failed to fork gmsh process");
  }
  if (pid == 0) {
    ::close(pipefd[0]);
    ::dup2(pipefd[1], STDOUT_FILENO);
    ::dup2(pipefd[1], STDERR_FILENO);
    ::close(pipefd[1]);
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
        const_cast<char*>("-v"), const_cast<char*>("1"),
        const_cast<char*>("-nopopup"), const_cast<char*>("-"), nullptr};
    ::execvp(gmsh_bin.c_str(), argv);
    _exit(127);
  }
  ::close(pipefd[1]);
  ::fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
  int status = 0;
  char buf[2048];
  auto drain_pipe = [&] {
    for (ssize_t n = 0; (n = ::read(pipefd[0], buf, sizeof(buf))) > 0;) {
      out_log.append(buf, static_cast<std::size_t>(n));
    }
  };
  while (true) {
    drain_pipe();
    if (cancel.is_cancelled()) {
      ::kill(pid, SIGTERM);
      ::waitpid(pid, &status, 0);
      drain_pipe();
      ::close(pipefd[0]);
      return Status::err(ErrorCode::Cancelled, "Gmsh meshing cancelled");
    }
    if (::waitpid(pid, &status, WNOHANG) != 0) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
  }
  drain_pipe();
  ::close(pipefd[0]);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    return Status::err(ErrorCode::FacetingError, "Gmsh exited with error: " + out_log);
  }
  return Status::ok();
}

}  // namespace detail
}  // namespace meshx
