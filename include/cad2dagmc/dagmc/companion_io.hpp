// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <string_view>

#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/dagmc/dagmc_model.hpp"

namespace cad2dagmc {

// Write a ParaView-compatible ASCII VTK PolyData file with volume_id,
// surface_id, and material_id cell arrays (Step 7.6).
Status write_vtk(const DagmcModel& model, std::string_view filepath);

// Write a single volume's outward-oriented triangle shell as a binary STL file.
Status write_volume_stl(const FacetModel& mesh,
                        std::uint32_t vol_idx,
                        std::string_view filepath);

}  // namespace cad2dagmc
