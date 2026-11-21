// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <map>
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

// GLSL 3.30 Core shader sources for the studio gradient backdrop and 3D scene.
const char* backdrop_vertex_shader();
const char* backdrop_fragment_shader();
const char* scene_vertex_shader();
const char* scene_fragment_shader();

// Builds flat interleaved triangle + open-edge vertex buffers colored by mode.
ViewportVertexBuffers build_scene_buffers(
    const api::MeshBuffer& mesh,
    ColorByMode color_by,
    const std::map<std::uint32_t, std::string>& vol_materials,
    const std::map<std::uint32_t, std::string>& surf_bcs);

// Builds a subtle ground reference grid centered under the model bounding box.
std::vector<float> build_ground_grid(const BBox& bbox, bool dark_theme);

}  // namespace cad2dagmc::gui
