// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "cad2dagmc/core/math.hpp"
#include "cad2dagmc/core/result.hpp"

namespace cad2dagmc::api {

struct InspectVolume {
  std::uint32_t id = 0;
  std::string name;
  double volume = 0.0;
  Rgb color;
  std::size_t open_edges = 0;
};

struct InspectSummary {
  std::string filepath;
  std::string format;
  std::string working_unit;
  std::string source_unit;
  double unit_scale = 1.0;
  bool faceted_input = false;
  std::size_t volume_count = 0;
  std::size_t surface_count = 0;
  std::size_t curve_count = 0;
  std::size_t vertex_count = 0;
  BBox bbox;
  std::vector<InspectVolume> volumes;
};

// Facade inspection entry point (no OCCT types cross cad2dagmc_api).
Result<InspectSummary> inspect_file(std::string_view filepath);

}  // namespace cad2dagmc::api
