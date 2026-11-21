// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "cad2dagmc/core/entity_id.hpp"
#include "cad2dagmc/core/math.hpp"
#include "cad2dagmc/core/result.hpp"
#include "cad2dagmc/facet/faceted_model.hpp"
#include "cad2dagmc/geom/model.hpp"

namespace cad2dagmc {

enum class BoundaryKind {
  Reflecting,
  Vacuum,
  White,
  Periodic,
};

const char* boundary_kind_name(BoundaryKind kind);

struct MaterialDef {
  std::string name;  // Bare material name (without "mat:" prefix)
  Rgb color;
  std::string notes;
};

// Validate a DAGMC material name against MOAB's 32-byte NAME tag limit.
// Full tag is "mat:<name>" -> bare name must be 1..27 printable ASCII chars.
Status validate_material_name(std::string_view name);

class MaterialRegistry {
 public:
  Status add(const MaterialDef& def);
  const MaterialDef* find(std::string_view name) const;
  const std::vector<MaterialDef>& all() const { return defs_; }

 private:
  std::vector<MaterialDef> defs_;
};

struct AssignmentConflict {
  VolumeId volume;
  std::string existing_material;
  std::string new_material;
};

struct AssignmentReport {
  std::size_t assigned = 0;
  std::vector<AssignmentConflict> conflicts;
};

// Material assignment strategies on geom::Model (overwrite=false records conflicts).
AssignmentReport assign_from_cad_names(geom::Model& model, bool overwrite = false);
AssignmentReport assign_material_by_glob(geom::Model& model,
                                         std::string_view pattern,
                                         std::string_view material,
                                         bool overwrite = false);
AssignmentReport assign_material_by_color(geom::Model& model,
                                          Rgb color,
                                          std::string_view material,
                                          float tol = 0.05f,
                                          bool overwrite = false);
AssignmentReport assign_material_to_volumes(geom::Model& model,
                                            const std::vector<VolumeId>& ids,
                                            std::string_view material,
                                            bool overwrite = false);
std::vector<VolumeId> find_unassigned_volumes(const geom::Model& model);

// Surface boundary conditions on geom::Model (by plane: dot(p - point, normal) == 0).
std::size_t assign_bc_by_plane(geom::Model& model,
                               Vec3 plane_point,
                               Vec3 plane_normal,
                               BoundaryKind kind,
                               double tol = 1e-4);
Status validate_boundary_conditions(const geom::Model& model);

// Graveyard generator (Step 5.4): adds a closed hollow box shell around the
// model bounding box, tagged "Graveyard", never fused with interior geometry.
struct GraveyardOptions {
  double margin_fraction = 0.20;  // Expand bbox by 20% of diagonal if margin_abs <= 0
  double margin_abs = 0.0;        // Absolute margin in working units (> 0 overrides fraction)
  double thickness = 5.0;         // Shell wall thickness in working units
};

Status add_graveyard(FacetModel& mesh, const GraveyardOptions& opts = {});

}  // namespace cad2dagmc
