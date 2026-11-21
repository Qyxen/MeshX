// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <algorithm>
#include <cmath>

namespace cad2dagmc::geom {

// Explicit tolerances in working units (default: cm).
// No algorithm should hide magic tolerance defaults internally.
struct ToleranceContext {
  double fuzzy = 1e-6;         // BOPAlgo_Builder fuzzy value
  double sewing = 1e-5;        // BRepBuilderAPI_Sewing tolerance
  double merge = 1e-6;         // Near-miss interface detection tolerance
  double deflection = 1e-3;    // Linear chordal faceting deflection
  double angular_deg = 15.0;   // Angular faceting deflection (degrees)
  double seal = 1e-5;          // Fallback T-junction sealing tolerance
};

// Derive scale-appropriate tolerances from the model bounding-box diagonal.
// Works across extreme scales (1e-6 .. 1e6 working units).
inline ToleranceContext auto_tolerances(double model_diagonal) {
  const double diag = (std::isfinite(model_diagonal) && model_diagonal > 0.0)
                          ? model_diagonal
                          : 10.0;
  ToleranceContext tol;
  tol.fuzzy = std::max(1e-12, diag * 1e-7);
  tol.sewing = std::max(1e-11, diag * 1e-6);
  tol.merge = std::max(1e-12, diag * 1e-7);
  tol.deflection = std::max(1e-9, diag * 1e-3);
  tol.angular_deg = 15.0;
  tol.seal = std::max(1e-11, diag * 1e-6);
  return tol;
}

}  // namespace cad2dagmc::geom
