// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "cad2dagmc/facet/faceted_model.hpp"

namespace cad2dagmc {

struct DagmcGroup {
  std::uint32_t global_id = 0;
  std::string name;  // e.g. "mat:steel", "mat:Graveyard", "boundary:Reflecting"
  std::vector<std::uint32_t> vol_indices;   // 0-based indices into volumes
  std::vector<std::uint32_t> surf_indices;  // 0-based indices into surfaces
};

struct ProvenanceInfo {
  std::string tool_version = "0.1.0";
  std::string working_unit = "cm";
  std::string source_unit = "cm";
  double unit_scale = 1.0;
};

struct DagmcModel {
  FacetModel mesh;
  std::vector<DagmcGroup> groups;
  ProvenanceInfo provenance;
};

// Build material ("mat:<name>") and BC ("boundary:<kind>") groups from mesh.
DagmcModel make_dagmc_model(FacetModel mesh, ProvenanceInfo prov = {});

}  // namespace cad2dagmc
