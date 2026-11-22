// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "cad2dagmc/core/math.hpp"

namespace cad2dagmc {

struct FacetSurface {
  std::uint32_t global_id = 0;
  std::vector<std::array<std::uint32_t, 3>> tris;  // 0-based indices into nodes
  std::int32_t fwd_vol = -1;  // 0-based index into volumes, or -1 (exterior)
  std::int32_t rev_vol = -1;  // 0-based index into volumes, or -1 (exterior)
  std::string bc;             // Optional boundary condition (e.g. "Reflecting")
};

struct FacetVolume {
  std::uint32_t global_id = 0;
  std::string name;
  std::string material;
  std::vector<std::uint32_t> surf_indices;  // 0-based indices into surfaces
  std::vector<std::array<std::uint32_t, 4>> tets;  // Optional conformal 3D tetrahedra
};

struct FacetModel {
  std::vector<Vec3> nodes;
  std::vector<FacetSurface> surfaces;
  std::vector<FacetVolume> volumes;
  double faceting_tol = 1e-3;
  double geometry_resabs = 1e-6;
};

// Half-edge watertightness check for one volume (0 means watertight).
std::size_t count_volume_open_edges(const FacetModel& model,
                                    std::uint32_t vol_idx);

// Signed enclosed volume (positive when normals point outward).
double volume_signed_volume(const FacetModel& model, std::uint32_t vol_idx);

// Total number of 3D tetrahedral elements across all volumes.
std::size_t total_tetrahedra(const FacetModel& model);

// Extract open half-edge coordinate pairs across all volumes.
std::vector<std::pair<Vec3, Vec3>> collect_open_edge_segments(const FacetModel& model);

// Derive conformal boundary + shared interface FacetSurfaces directly from volume tets.
void skin_tet_volumes_to_surfaces(FacetModel& model);

// Weld coincident vertices strictly along open boundary edges of `vol_idx`.
std::size_t weld_volume_open_vertices(FacetModel& mesh,
                                      std::uint32_t vol_idx,
                                      double edge_tol);

}  // namespace cad2dagmc
