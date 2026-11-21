// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "cad2dagmc/facet/faceted_model.hpp"

namespace cad2dagmc {

struct DagmcGroup {
  std::uint32_t global_id = 0;
  std::string name;  // e.g. "mat:steel", "mat:Graveyard"
  std::vector<std::uint32_t> vol_indices;  // 0-based indices into volumes
};

struct DagmcModel {
  FacetModel mesh;
  std::vector<DagmcGroup> groups;
};

// Build material groups ("mat:<name>") from FacetVolume::material fields.
DagmcModel make_dagmc_model(FacetModel mesh);

}  // namespace cad2dagmc
