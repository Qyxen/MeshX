// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "cad2dagmc/api/project.hpp"

namespace cad2dagmc::gui {

// Immutable value copy of Project metadata read by the GUI thread while a
// background PipelineWorker mutates api::Project (fixes GUI-0.3 / I4 race).
struct ProjectSnapshot {
  std::vector<api::VolumeSummary> volumes;
  std::vector<api::SurfaceSummary> surfaces;
  std::map<std::uint32_t, api::MeshSizeOverride> vol_mesh_sizes;
  std::map<std::uint32_t, api::MeshSizeOverride> surf_mesh_sizes;
  bool has_geometry = false;
  bool has_facets = false;
  std::uint64_t revision = 0;
};

struct FacetPresetValues {
  double deflection = 0.01;
  double angular_deg = 15.0;
};

// Single source of truth for Facet presets (0=Medium, 1=Coarse, 2=Fine).
inline FacetPresetValues facet_preset_values(int index) {
  if (index == 1) return {0.05, 25.0};
  if (index == 2) return {0.002, 8.0};
  return {0.01, 15.0};
}

}  // namespace cad2dagmc::gui
