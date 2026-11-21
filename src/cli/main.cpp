// SPDX-License-Identifier: BSD-3-Clause
#include <cstdio>
#include <string_view>

#include "cad2dagmc/api/inspect.hpp"

int main(int argc, char** argv) {
  if (argc < 3 || std::string_view(argv[1]) != "inspect") {
    std::fprintf(stderr, "Usage: cad2dagmc inspect <cad-file>\n");
    return 2;
  }

  auto res = cad2dagmc::api::inspect_file(argv[2]);
  if (res.is_err()) {
    std::fprintf(stderr, "Error: %s\n", res.error().message.c_str());
    return 1;
  }

  const auto& s = res.value();
  std::printf("File:   %s\nFormat: %s\n", s.filepath.c_str(), s.format.c_str());
  std::printf("Units:  %s (source: %s, scale: %.6g)\n",
              s.working_unit.c_str(), s.source_unit.c_str(), s.unit_scale);
  std::printf("Counts: volumes=%zu, surfaces=%zu, curves=%zu, vertices=%zu\n",
              s.volume_count, s.surface_count, s.curve_count, s.vertex_count);
  std::printf("BBox:   [%.4g, %.4g, %.4g] .. [%.4g, %.4g, %.4g]\n",
              s.bbox.lo.x, s.bbox.lo.y, s.bbox.lo.z,
              s.bbox.hi.x, s.bbox.hi.y, s.bbox.hi.z);
  for (const auto& v : s.volumes) {
    std::printf("  [%u] %-20s vol=%.6g  rgb=(%.2f,%.2f,%.2f)\n",
                v.id, v.name.c_str(), v.volume, v.color.r, v.color.g, v.color.b);
  }
  return 0;
}
