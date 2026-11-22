// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <algorithm>
#include <string>
#include <unordered_set>
#include <vector>

#include "meshx/core/bvh.hpp"
#include "meshx/core/entity_id.hpp"
#include "meshx/core/logger.hpp"
#include "meshx/core/math.hpp"
#include "meshx/core/predicates.hpp"
#include "meshx/core/progress.hpp"
#include "meshx/core/result.hpp"
#include "meshx/core/units.hpp"

using namespace meshx;

MESHX_TEST("StrongId validity, ordering, and hashing") {
  VolumeId empty{};
  VolumeId v1{1};
  VolumeId v2{2};
  MESHX_CHECK(!empty.valid());
  MESHX_CHECK(v1.valid());
  MESHX_CHECK(v1 < v2);

  std::unordered_set<VolumeId> set = {v1, v2};
  MESHX_CHECK(set.count(v1) == 1);
  MESHX_CHECK(set.count(VolumeId{3}) == 0);
}

MESHX_TEST("Math and BBox operations") {
  Vec3 a{1.0, 0.0, 0.0};
  Vec3 b{0.0, 1.0, 0.0};
  Vec3 c = cross(a, b);
  MESHX_APPROX(c.z, 1.0, 1e-12);
  MESHX_APPROX(dot(a, b), 0.0, 1e-12);

  BBox box;
  MESHX_CHECK(box.empty());
  box.expand({0.0, 0.0, 0.0});
  box.expand({2.0, 4.0, 6.0});
  MESHX_CHECK(!box.empty());
  MESHX_APPROX(box.center().x, 1.0, 1e-12);
  MESHX_APPROX(box.center().y, 2.0, 1e-12);
  MESHX_APPROX(box.center().z, 3.0, 1e-12);

  Ray hit_ray{{-1.0, 1.0, 1.0}, {1.0, 0.0, 0.0}};
  Ray miss_ray{{-1.0, 10.0, 1.0}, {1.0, 0.0, 0.0}};
  MESHX_CHECK(box.intersect_ray(hit_ray, 0.0, 100.0));
  MESHX_CHECK(!box.intersect_ray(miss_ray, 0.0, 100.0));
}

MESHX_TEST("Result<T> and Status") {
  Result<int> ok = Result<int>::ok(42);
  MESHX_REQUIRE(ok.is_ok());
  MESHX_CHECK(ok.value() == 42);

  Result<int> bad = Result<int>::err(ErrorCode::IoError, "missing file", 7);
  MESHX_REQUIRE(bad.is_err());
  MESHX_CHECK(bad.error().code == ErrorCode::IoError);
  MESHX_CHECK(bad.error().entity_id == 7);

  Status s_ok = Status::ok();
  MESHX_CHECK(s_ok.is_ok());
  Status s_err = Status::err(ErrorCode::Cancelled, "cancelled");
  MESHX_CHECK(s_err.is_err());
}

MESHX_TEST("Units conversion") {
  MESHX_APPROX(unit_scale_factor(LengthUnit::Millimeter, LengthUnit::Centimeter),
             0.1, 1e-15);
  MESHX_APPROX(unit_scale_factor(LengthUnit::Meter, LengthUnit::Centimeter),
             100.0, 1e-15);
  MESHX_CHECK(parse_unit("cm") == LengthUnit::Centimeter);
  MESHX_CHECK(parse_unit("mm") == LengthUnit::Millimeter);
  MESHX_CHECK(!parse_unit("furlong").has_value());
}

MESHX_TEST("Logger, CancelToken, ProgressSink") {
  std::vector<std::string> captured;
  Logger logger(
      [&](LogLevel, std::string_view msg) { captured.emplace_back(msg); },
      LogLevel::Warn);
  logger.info("ignored");
  logger.warn("kept");
  MESHX_REQUIRE(captured.size() == 1);
  MESHX_CHECK(captured[0] == "kept");

  CancelToken token;
  MESHX_CHECK(!token.is_cancelled());
  token.cancel();
  MESHX_CHECK(token.is_cancelled());

  double last_frac = -1.0;
  ProgressSink sink = [&](double f, std::string_view) { last_frac = f; };
  report_progress(sink, 0.5, "halfway");
  MESHX_APPROX(last_frac, 0.5, 1e-12);
}

MESHX_TEST("Predicates: signed volume and ray-triangle intersection") {
  // Unit cube [0,1]^3 triangulated into 12 outward-oriented triangles.
  const Vec3 v[8] = {
      {0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0},
      {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1},
  };
  const int tris[12][3] = {
      {0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7},
      {0, 1, 5}, {0, 5, 4}, {2, 3, 7}, {2, 7, 6},
      {0, 4, 7}, {0, 7, 3}, {1, 2, 6}, {1, 6, 5},
  };
  double vol = 0.0;
  for (const auto& t : tris) {
    vol += signed_tet_volume(v[t[0]], v[t[1]], v[t[2]]);
  }
  MESHX_APPROX(vol, 1.0, 1e-12);

  Ray ray{{0.25, 0.25, -2.0}, {0.0, 0.0, 1.0}};
  auto hit = ray_triangle_intersect(ray, {0, 0, 0}, {1, 0, 0}, {0, 1, 0});
  MESHX_REQUIRE(hit.has_value());
  MESHX_APPROX(*hit, 2.0, 1e-12);

  Ray parallel{{0.25, 0.25, 1.0}, {1.0, 0.0, 0.0}};
  MESHX_CHECK(!ray_triangle_intersect(parallel, {0, 0, 0}, {1, 0, 0}, {0, 1, 0})
                 .has_value());
}

MESHX_TEST("BVH box query, ray query, and overlapping pairs") {
  std::vector<BBox> boxes;
  for (int i = 0; i < 16; ++i) {
    BBox b;
    b.expand({static_cast<double>(i * 2), 0.0, 0.0});
    b.expand({static_cast<double>(i * 2 + 1), 1.0, 1.0});
    boxes.push_back(b);
  }
  // Add one overlapping box touching boxes 2 and 3.
  BBox overlap;
  overlap.expand({4.5, 0.0, 0.0});
  overlap.expand({6.5, 1.0, 1.0});
  boxes.push_back(overlap);

  Bvh bvh;
  bvh.build(boxes);

  std::vector<std::uint32_t> hits;
  bvh.query_ray({{-1.0, 0.5, 0.5}, {1.0, 0.0, 0.0}}, 0.0, 100.0, hits);
  MESHX_CHECK(hits.size() == boxes.size());

  auto pairs = bvh.overlapping_pairs(boxes);
  MESHX_REQUIRE(pairs.size() == 2);
  MESHX_CHECK(pairs[0].first == 2);
  MESHX_CHECK(pairs[0].second == 16);
  MESHX_CHECK(pairs[1].first == 3);
  MESHX_CHECK(pairs[1].second == 16);

  // Degenerate case: empty BVH.
  Bvh empty_bvh;
  empty_bvh.build({});
  MESHX_CHECK(empty_bvh.empty());
  hits.clear();
  empty_bvh.query_box(overlap, hits);
  MESHX_CHECK(hits.empty());
}
