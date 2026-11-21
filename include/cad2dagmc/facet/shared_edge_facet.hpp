// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <TopoDS_Shape.hxx>

#include <cstddef>
#include <string>
#include <vector>

#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/facet/faceted_model.hpp"

namespace cad2dagmc {

struct SharedEdgeFacetParams {
  double linear_deflection = 1e-2;
  double angular_deflection_deg = 15.0;
  double min_mesh_size = 0.0;  // <= 0 uses OCCT default
  bool relative = false;
  bool parallel = true;
};

struct SharedEdgeFacetOutput {
  FacetModel model;
  std::size_t edge_mismatches = 0;  // Edges where adjacent faces disagreed in node count
};

// Watertight-by-construction tessellation (ADR-2):
// Maps shared TopoDS_Vertex and TopoDS_Edge discretizations directly into a
// single global node table with zero spatial welding.
Result<SharedEdgeFacetOutput> facet_occt_shared_edge(
    const TopoDS_Shape& shape,
    const SharedEdgeFacetParams& params,
    const std::vector<std::string>& solid_materials = {});

}  // namespace cad2dagmc
