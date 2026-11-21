// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "cad2dagmc/core/math.hpp"
#include "cad2dagmc/core/progress.hpp"
#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/dagmc/dagmc_model.hpp"

namespace cad2dagmc::verify {

enum class Severity {
  Info,
  Warning,
  Error,
};

struct OpenEdge {
  Vec3 a;
  Vec3 b;
  std::uint32_t volume_id = 0;
  std::uint32_t surface_id = 0;
};

struct VerifyIssue {
  Severity severity = Severity::Error;
  std::string code;
  std::uint32_t entity_id = 0;
  Vec3 location;
  std::string message;
  std::string suggested_fix;
};

struct VolumeVerifyRow {
  std::uint32_t global_id = 0;
  std::string name;
  std::string material;
  double signed_volume = 0.0;
  std::size_t open_edges = 0;
  std::size_t non_manifold_edges = 0;
  std::size_t ray_parity_leaks = 0;
};

struct VerifyOptions {
  std::size_t ray_samples = 1000;      // Deterministic rays per volume (0 disables)
  std::size_t overlap_samples = 500;   // Sample points per volume pair (0 disables)
  std::uint64_t seed = 42;
  bool require_materials = true;
  ProgressSink progress;
  CancelToken cancel;
};

struct VerifyReport {
  bool watertight = true;
  bool passed = true;
  std::size_t total_volumes = 0;
  std::size_t total_surfaces = 0;
  std::size_t total_triangles = 0;
  std::size_t total_open_edges = 0;
  std::size_t total_non_manifold_edges = 0;
  std::size_t total_ray_leaks = 0;
  std::size_t total_faceted_overlaps = 0;
  std::size_t duplicate_triangles = 0;
  std::size_t unreferenced_nodes = 0;
  std::vector<VolumeVerifyRow> volumes;
  std::vector<OpenEdge> open_edge_coords;
  std::vector<VerifyIssue> issues;
};

// Run watertight, orientation, topology, ray-parity, and faceted overlap audits.
VerifyReport verify_dagmc_model(const DagmcModel& model,
                                const VerifyOptions& opts = {});

// Format a human-readable console summary table.
std::string format_verify_report_text(const VerifyReport& report);

// Write a versioned JSON verification report (schema version 1).
Status write_verify_report_json(const VerifyReport& report,
                                std::string_view filepath);

}  // namespace cad2dagmc::verify
