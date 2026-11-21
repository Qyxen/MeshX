// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/core/bvh.hpp"

#include <algorithm>
#include <numeric>

namespace cad2dagmc {

namespace {
constexpr std::uint32_t kLeafMaxItems = 4;

int longest_axis(const BBox& box) {
  const Vec3 e = box.extent();
  if (e.y > e.x && e.y >= e.z) return 1;
  if (e.z > e.x && e.z > e.y) return 2;
  return 0;
}
}  // namespace

void Bvh::build(const std::vector<BBox>& boxes) {
  nodes_.clear();
  indices_.resize(boxes.size());
  std::iota(indices_.begin(), indices_.end(), 0u);
  if (boxes.empty()) {
    return;
  }
  nodes_.reserve(boxes.size() * 2);
  build_node(boxes, 0, static_cast<std::uint32_t>(boxes.size()));
}

std::uint32_t Bvh::build_node(const std::vector<BBox>& boxes,
                              std::uint32_t start,
                              std::uint32_t end) {
  const std::uint32_t node_idx = static_cast<std::uint32_t>(nodes_.size());
  nodes_.push_back(Node{});

  BBox bounds;
  BBox centroids;
  for (std::uint32_t i = start; i < end; ++i) {
    const BBox& b = boxes[indices_[i]];
    bounds.expand_box(b);
    if (!b.empty()) {
      centroids.expand(b.center());
    }
  }
  nodes_[node_idx].box = bounds;

  const std::uint32_t count = end - start;
  if (count <= kLeafMaxItems) {
    nodes_[node_idx].first = start;
    nodes_[node_idx].count = count;
    return node_idx;
  }

  const int axis = longest_axis(centroids);
  const std::uint32_t mid = start + count / 2;
  std::nth_element(indices_.begin() + start,
                   indices_.begin() + mid,
                   indices_.begin() + end,
                   [&](std::uint32_t a, std::uint32_t b) {
                     return boxes[a].center()[axis] < boxes[b].center()[axis];
                   });

  const std::uint32_t left = build_node(boxes, start, mid);
  const std::uint32_t right = build_node(boxes, mid, end);
  nodes_[node_idx].left = left;
  nodes_[node_idx].right = right;
  return node_idx;
}

void Bvh::query_box(const BBox& box, std::vector<std::uint32_t>& out) const {
  if (nodes_.empty() || box.empty()) {
    return;
  }
  std::vector<std::uint32_t> stack = {0};
  while (!stack.empty()) {
    const Node& node = nodes_[stack.back()];
    stack.pop_back();
    if (!node.box.overlaps(box)) {
      continue;
    }
    if (node.count > 0) {
      for (std::uint32_t i = 0; i < node.count; ++i) {
        out.push_back(indices_[node.first + i]);
      }
    } else {
      stack.push_back(node.left);
      stack.push_back(node.right);
    }
  }
}

void Bvh::query_ray(const Ray& ray,
                    double t_min,
                    double t_max,
                    std::vector<std::uint32_t>& out) const {
  if (nodes_.empty()) {
    return;
  }
  std::vector<std::uint32_t> stack = {0};
  while (!stack.empty()) {
    const Node& node = nodes_[stack.back()];
    stack.pop_back();
    if (!node.box.intersect_ray(ray, t_min, t_max)) {
      continue;
    }
    if (node.count > 0) {
      for (std::uint32_t i = 0; i < node.count; ++i) {
        out.push_back(indices_[node.first + i]);
      }
    } else {
      stack.push_back(node.left);
      stack.push_back(node.right);
    }
  }
}

std::vector<std::pair<std::uint32_t, std::uint32_t>> Bvh::overlapping_pairs(
    const std::vector<BBox>& boxes) const {
  std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;
  std::vector<std::uint32_t> hits;
  for (std::uint32_t i = 0; i < boxes.size(); ++i) {
    hits.clear();
    query_box(boxes[i], hits);
    for (std::uint32_t j : hits) {
      if (i < j && boxes[i].overlaps(boxes[j])) {
        pairs.emplace_back(i, j);
      }
    }
  }
  return pairs;
}

}  // namespace cad2dagmc
