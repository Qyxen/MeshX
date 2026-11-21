// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string_view>
#include <utility>
#include <vector>

#include "cad2dagmc/core/entity_id.hpp"
#include "cad2dagmc/core/math.hpp"
#include "cad2dagmc/geom/model.hpp"

namespace cad2dagmc::geom {

// Topology adjacency queries
std::vector<SurfaceId> surfaces_of_volume(const Model& model, VolumeId vid);
std::vector<VolumeId> volumes_of_surface(const Model& model, SurfaceId sid);
std::vector<CurveId> curves_of_surface(const Model& model, SurfaceId sid);
std::vector<VertexId> vertices_of_curve(const Model& model, CurveId cid);

// Spatial queries (using OCCT BRepClass3d / BRepExtrema)
std::vector<VolumeId> classify_point(const Model& model,
                                     Vec3 point,
                                     double tol = 1e-7);
double min_volume_distance(const Model& model, VolumeId v1, VolumeId v2);
double min_surface_distance(const Model& model, SurfaceId s1, SurfaceId s2);

// Selection helpers
std::vector<VolumeId> select_volumes_by_glob(const Model& model,
                                             std::string_view pattern);
std::vector<VolumeId> select_volumes_by_regex(const Model& model,
                                              std::string_view pattern);
std::vector<VolumeId> select_volumes_in_bbox(const Model& model,
                                             const BBox& box);
std::vector<VolumeId> select_volumes_by_color(const Model& model,
                                              Rgb color,
                                              float tol = 0.05f);

}  // namespace cad2dagmc::geom
