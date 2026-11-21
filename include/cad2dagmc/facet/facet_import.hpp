// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string_view>

#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/core/units.hpp"
#include "cad2dagmc/facet/faceted_model.hpp"

namespace cad2dagmc {

struct FacetImportOptions {
  LengthUnit source_unit = LengthUnit::Centimeter;
  LengthUnit working_unit = LengthUnit::Centimeter;
  double weld_tol = 1e-6;  // In working units
};

// Import a faceted file (STL ASCII/binary, OBJ, PLY ASCII, OFF) into a
// welded, outward-oriented FacetModel (one volume per connected shell).
Result<FacetModel> import_faceted_file(std::string_view filepath,
                                       const FacetImportOptions& opts = {});

}  // namespace cad2dagmc
