// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/core/units.hpp"
#include "cad2dagmc/geom/model.hpp"

namespace cad2dagmc::geom {

enum class CadFormat {
  Step,
  Iges,
  Brep,
  Stl,
  Obj,
  Ply,
  Off,
  Msh,
  Vtk,
  External,
  Unknown,
};

struct ConverterHook {
  std::string extension;         // Lowercase with leading dot, e.g. ".fcstd"
  std::string command_template;  // Uses {input} and {output} placeholders
};

struct CadImportOptions {
  LengthUnit working_unit = LengthUnit::Centimeter;
  std::optional<LengthUnit> override_source_unit;  // Overrides file header unit
  bool sew_shells = true;                          // Sew open shells into solids
  double sewing_tol = 1e-5;
  std::vector<ConverterHook> converters;
};

// Detect format by magic bytes first, then file extension.
CadFormat probe_cad_format(std::string_view filepath);
const char* cad_format_name(CadFormat fmt);

// Import a B-Rep CAD file (STEP, IGES, BREP, or via ConverterHook) into a Model.
Result<Model> import_cad(std::string_view filepath,
                         const CadImportOptions& opts = {});

// Import an in-memory OCCT BREP string/buffer (for Python CadQuery/build123d).
Result<Model> import_brep_bytes(std::string_view brep_data,
                                const CadImportOptions& opts = {});

}  // namespace cad2dagmc::geom
