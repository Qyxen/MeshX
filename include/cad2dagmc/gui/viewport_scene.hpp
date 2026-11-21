// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "cad2dagmc/api/project.hpp"

namespace cad2dagmc::gui {

enum class ColorByMode {
  Volume = 0,
  Material = 1,
  Status = 2,
  BoundaryCondition = 3,
};

struct ViewportVertexBuffers {
  std::vector<float> triangles;   // pos(3) + normal(3) + rgb(3)
  std::vector<float> open_edges;  // pos(3) + normal(3) + rgb(3)
  BBox bbox;
};

struct PickResult {
  std::uint32_t volume_id = 0;
  std::uint32_t surface_id = 0;
  Vec3 hit_point;
  bool hit = false;
};

// GLSL 3.30 Core shader sources for the studio gradient backdrop and 3D scene.
const char* backdrop_vertex_shader();
const char* backdrop_fragment_shader();
const char* scene_vertex_shader();
const char* scene_fragment_shader();

// Builds flat interleaved triangle + open-edge vertex buffers colored by mode,
// respecting hidden volumes and selection/hover highlights.
ViewportVertexBuffers build_scene_buffers(
    const api::MeshBuffer& mesh,
    ColorByMode color_by,
    const std::map<std::uint32_t, std::string>& vol_materials,
    const std::map<std::uint32_t, std::string>& surf_bcs,
    const std::set<std::uint32_t>& selected_volumes = {},
    const std::set<std::uint32_t>& hidden_volumes = {},
    std::uint32_t hovered_volume = 0,
    std::uint32_t selected_surface = 0);

// Builds a subtle ground reference grid centered under the model bounding box.
std::vector<float> build_ground_grid(const BBox& bbox, bool dark_theme);

// Builds inner + outer wireframe boxes previewing the DAGMC graveyard shell.
std::vector<float> build_graveyard_wireframe(const BBox& bbox,
                                             double margin_fraction,
                                             double thickness);

// Exact Möller-Trumbore ray-triangle picking against visible, unclipped triangles.
PickResult pick_mesh_ray(const api::MeshBuffer& mesh,
                         const Vec3& ray_origin,
                         const Vec3& ray_dir,
                         const std::set<std::uint32_t>& hidden_volumes,
                         bool clip_enabled,
                         const std::array<double, 4>& clip_plane);

}  // namespace cad2dagmc::gui
