// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <utility>
#include <vector>

#include "cad2dagmc/core/math.hpp"

namespace cad2dagmc {

// Simple median-split AABB bounding volume hierarchy over 0-based item indices.
class Bvh {
 public:
  void build(const std::vector<BBox>& boxes);
  bool empty() const { return nodes_.empty(); }

  void query_box(const BBox& box, std::vector<std::uint32_t>& out) const;
  void query_ray(const Ray& ray,
                 double t_min,
                 double t_max,
                 std::vector<std::uint32_t>& out) const;

  // Returns unique pairs (i, j) with i < j whose bounding boxes overlap.
  std::vector<std::pair<std::uint32_t, std::uint32_t>> overlapping_pairs(
      const std::vector<BBox>& boxes) const;

 private:
  struct Node {
    BBox box;
    std::uint32_t left = 0;   // Child node index when count == 0
    std::uint32_t right = 0;  // Child node index when count == 0
    std::uint32_t first = 0;  // Start index in indices_ when count > 0
    std::uint32_t count = 0;  // Leaf item count (0 means internal node)
  };

  std::uint32_t build_node(const std::vector<BBox>& boxes,
                           std::uint32_t start,
                           std::uint32_t end);

  std::vector<Node> nodes_;
  std::vector<std::uint32_t> indices_;
};

}  // namespace cad2dagmc
