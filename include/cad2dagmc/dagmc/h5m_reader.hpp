// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>

#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/dagmc/dagmc_model.hpp"

namespace cad2dagmc {

// Read a MOAB/DAGMC .h5m file into a DagmcModel (nodes, surfaces, volumes,
// sense pairs, material/BC groups, tolerances, and /cad2dagmc provenance).
Result<DagmcModel> read_h5m(std::string_view filepath);

struct RetagOptions {
  // Rename existing materials: old_name -> new_name (bare names without "mat:")
  std::map<std::string, std::string> rename_materials;
  // Override material by volume global_id: global_id -> new_material
  std::map<std::uint32_t, std::string> volume_materials;
  // Override surface BC by surface global_id: global_id -> bc ("Reflecting", etc.)
  std::map<std::uint32_t, std::string> surface_bcs;
};

// Retag an existing .h5m file without refaceting (Step 7.5).
Status retag_h5m(std::string_view in_path,
                 std::string_view out_path,
                 const RetagOptions& opts);

}  // namespace cad2dagmc
