// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string_view>

#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/dagmc/dagmc_model.hpp"

namespace cad2dagmc {

// Write a DagmcModel to a MOAB/DAGMC-compatible HDF5 (.h5m) file.
Status write_h5m(const DagmcModel& model, std::string_view filepath);

}  // namespace cad2dagmc
