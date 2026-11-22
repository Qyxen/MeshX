// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string_view>

#include "meshx/core/result.hpp"
#include "meshx/geom/model.hpp"

namespace meshx::geom {

// Persist a Model as a .meshx project directory containing:
//   - project.json (versioned schema: units, tolerances, volume metadata)
//   - geometry.brep (OCCT binary B-Rep via BinTools)
Status save_model_project(const Model& model, std::string_view dir_path);
Result<Model> load_model_project(std::string_view dir_path);

}  // namespace meshx::geom
