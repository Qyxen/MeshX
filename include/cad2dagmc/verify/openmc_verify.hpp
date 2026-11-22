// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "cad2dagmc/core/math.hpp"
#include "cad2dagmc/core/progress.hpp"
#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/dagmc/dagmc_model.hpp"
#include "cad2dagmc/verify/verify.hpp"

namespace cad2dagmc::verify {

struct OpenmcVerifyOptions {
  std::size_t particles = 10000;
  std::size_t volume_samples = 50000;
  std::string python_executable;  // Optional override (else auto-discovered)
  std::string dummy_material = "cad2dagmc_dummy";
  bool auto_dummy_materials = true;  // Assign dummy material to unassigned/void volumes
  bool auto_graveyard = true;        // Add temp graveyard shell if model has none
  bool run_transport = true;         // Fixed-source lost-particle test after volume calc
  ProgressSink progress;
  CancelToken cancel;
};

struct OpenmcVolumeResult {
  std::string material;
  double volume_cm3 = 0.0;
  double uncertainty_cm3 = 0.0;
};

struct OpenmcLostParticle {
  Vec3 position;
  std::string message;
};

struct OpenmcVerifyReport {
  bool openmc_available = false;
  bool passed = false;
  std::string openmc_version;
  std::string python_used;
  std::size_t particles_simulated = 0;
  std::size_t lost_particles = 0;
  std::vector<OpenmcVolumeResult> volumes;
  std::vector<OpenmcLostParticle> lost_locations;
  std::vector<VerifyIssue> issues;
  std::string text_report;
  std::string raw_log;
};

// Discover a Python interpreter that can import `openmc` (without requiring OpenMC in .deb).
std::string find_openmc_python(std::string_view hint = "");
bool is_openmc_available(std::string_view hint = "");

// Generate the standalone Python validation script executed inside a temp directory.
std::string build_openmc_validation_script(const std::string& h5m_filename,
                                           const std::string& result_filename,
                                           Vec3 inner_lo,
                                           Vec3 inner_hi,
                                           const OpenmcVerifyOptions& opts);

// Prepare a temporary .h5m with dummy materials (for unassigned volumes) and optional graveyard.
Status prepare_openmc_test_h5m(const DagmcModel& model,
                               std::string_view out_h5m_path,
                               const OpenmcVerifyOptions& opts,
                               Vec3& out_inner_lo,
                               Vec3& out_inner_hi);

// Run OpenMC DAGMC geometry validation (stochastic volumes + lost-particle transport).
Result<OpenmcVerifyReport> verify_with_openmc(const DagmcModel& model,
                                              const OpenmcVerifyOptions& opts = {});

}  // namespace cad2dagmc::verify
