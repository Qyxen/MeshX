// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string_view>

#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/geom/model.hpp"

namespace cad2dagmc::geom {

// Persist a Model as a .cad2dagmc project directory containing:
//   - project.json (versioned schema: units, tolerances, volume metadata)
//   - geometry.brep (OCCT binary B-Rep via BinTools)
Status save_model_project(const Model& model, std::string_view dir_path);
Result<Model> load_model_project(std::string_view dir_path);

}  // namespace cad2dagmc::geom
