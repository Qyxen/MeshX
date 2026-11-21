// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/geom/queries.hpp"

#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <TopExp_Explorer.hxx>
#include <gp_Pnt.hxx>

#include <cmath>
#include <limits>
#include <regex>
#include <unordered_set>

namespace cad2dagmc::geom {
namespace {

bool glob_match(std::string_view pattern, std::string_view text) {
  std::size_t pi = 0;
  std::size_t ti = 0;
  std::size_t star_p = std::string_view::npos;
  std::size_t star_t = 0;
  while (ti < text.size()) {
    if (pi < pattern.size() && (pattern[pi] == '?' || pattern[pi] == text[ti])) {
      ++pi;
      ++ti;
    } else if (pi < pattern.size() && pattern[pi] == '*') {
      star_p = pi++;
      star_t = ti;
    } else if (star_p != std::string_view::npos) {
      pi = star_p + 1;
      ti = ++star_t;
    } else {
      return false;
    }
  }
  while (pi < pattern.size() && pattern[pi] == '*') {
    ++pi;
  }
  return pi == pattern.size();
}

}  // namespace

std::vector<SurfaceId> surfaces_of_volume(const Model& model, VolumeId vid) {
  std::vector<SurfaceId> out;
  const TopoDS_Solid solid = model.solid_shape(vid);
  if (solid.IsNull()) {
    return out;
  }
  std::unordered_set<int> seen;
  for (TopExp_Explorer exp(solid, TopAbs_FACE); exp.More(); exp.Next()) {
    const int fi = model.face_map().FindIndex(exp.Current());
    if (fi > 0 && seen.insert(fi).second) {
      out.push_back(SurfaceId{static_cast<std::uint32_t>(fi)});
    }
  }
  return out;
}

std::vector<VolumeId> volumes_of_surface(const Model& model, SurfaceId sid) {
  std::vector<VolumeId> out;
  const SurfaceInfo* s = model.find_surface(sid);
  if (!s) {
    return out;
  }
  if (s->fwd_vol.valid()) {
    out.push_back(s->fwd_vol);
  }
  if (s->rev_vol.valid() && s->rev_vol != s->fwd_vol) {
    out.push_back(s->rev_vol);
  }
  return out;
}

std::vector<CurveId> curves_of_surface(const Model& model, SurfaceId sid) {
  std::vector<CurveId> out;
  const TopoDS_Face face = model.face_shape(sid);
  if (face.IsNull()) {
    return out;
  }
  std::unordered_set<int> seen;
  for (TopExp_Explorer exp(face, TopAbs_EDGE); exp.More(); exp.Next()) {
    const int ei = model.edge_map().FindIndex(exp.Current());
    if (ei > 0 && seen.insert(ei).second) {
      out.push_back(CurveId{static_cast<std::uint32_t>(ei)});
    }
  }
  return out;
}

std::vector<VertexId> vertices_of_curve(const Model& model, CurveId cid) {
  std::vector<VertexId> out;
  const TopoDS_Edge edge = model.edge_shape(cid);
  if (edge.IsNull()) {
    return out;
  }
  std::unordered_set<int> seen;
  for (TopExp_Explorer exp(edge, TopAbs_VERTEX); exp.More(); exp.Next()) {
    const int vi = model.vertex_map().FindIndex(exp.Current());
    if (vi > 0 && seen.insert(vi).second) {
      out.push_back(VertexId{static_cast<std::uint32_t>(vi)});
    }
  }
  return out;
}

std::vector<VolumeId> classify_point(const Model& model,
                                     Vec3 point,
                                     double tol) {
  std::vector<VolumeId> hits;
  const gp_Pnt gp_pt(point.x, point.y, point.z);
  BBox pt_box;
  pt_box.expand(point);
  pt_box.pad(tol);

  for (const VolumeInfo& v : model.volumes()) {
    if (!v.bbox.overlaps(pt_box)) {
      continue;
    }
    const TopoDS_Solid solid = model.solid_shape(v.id);
    if (solid.IsNull()) {
      continue;
    }
    BRepClass3d_SolidClassifier classifier(solid, gp_pt, tol);
    if (classifier.State() == TopAbs_IN || classifier.State() == TopAbs_ON) {
      hits.push_back(v.id);
    }
  }
  return hits;
}

double min_volume_distance(const Model& model, VolumeId v1, VolumeId v2) {
  const TopoDS_Solid s1 = model.solid_shape(v1);
  const TopoDS_Solid s2 = model.solid_shape(v2);
  if (s1.IsNull() || s2.IsNull()) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  BRepExtrema_DistShapeShape dist(s1, s2);
  return dist.IsDone() ? dist.Value() : std::numeric_limits<double>::quiet_NaN();
}

double min_surface_distance(const Model& model, SurfaceId s1, SurfaceId s2) {
  const TopoDS_Face f1 = model.face_shape(s1);
  const TopoDS_Face f2 = model.face_shape(s2);
  if (f1.IsNull() || f2.IsNull()) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  BRepExtrema_DistShapeShape dist(f1, f2);
  return dist.IsDone() ? dist.Value() : std::numeric_limits<double>::quiet_NaN();
}

std::vector<VolumeId> select_volumes_by_glob(const Model& model,
                                             std::string_view pattern) {
  std::vector<VolumeId> out;
  for (const VolumeInfo& v : model.volumes()) {
    if (glob_match(pattern, v.name)) {
      out.push_back(v.id);
    }
  }
  return out;
}

std::vector<VolumeId> select_volumes_by_regex(const Model& model,
                                              std::string_view pattern) {
  std::vector<VolumeId> out;
  try {
    const std::regex re(pattern.begin(), pattern.end());
    for (const VolumeInfo& v : model.volumes()) {
      if (std::regex_search(v.name, re)) {
        out.push_back(v.id);
      }
    }
  } catch (const std::regex_error&) {
    return {};
  }
  return out;
}

std::vector<VolumeId> select_volumes_in_bbox(const Model& model,
                                             const BBox& box) {
  std::vector<VolumeId> out;
  for (const VolumeInfo& v : model.volumes()) {
    if (v.bbox.overlaps(box)) {
      out.push_back(v.id);
    }
  }
  return out;
}

std::vector<VolumeId> select_volumes_by_color(const Model& model,
                                              Rgb color,
                                              float tol) {
  std::vector<VolumeId> out;
  for (const VolumeInfo& v : model.volumes()) {
    if (std::abs(v.color.r - color.r) <= tol &&
        std::abs(v.color.g - color.g) <= tol &&
        std::abs(v.color.b - color.b) <= tol) {
      out.push_back(v.id);
    }
  }
  return out;
}

}  // namespace cad2dagmc::geom
