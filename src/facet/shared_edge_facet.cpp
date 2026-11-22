// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/facet/shared_edge_facet.hpp"

#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepTools.hxx>
#include <BRep_Tool.hxx>
#include <IMeshTools_MeshAlgoType.hxx>
#include <IMeshTools_Parameters.hxx>
#include <Poly_PolygonOnTriangulation.hxx>
#include <Poly_Triangulation.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cad2dagmc {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr std::uint32_t kUnmapped = std::numeric_limits<std::uint32_t>::max();

Vec3 to_vec3(const gp_Pnt& p) { return {p.X(), p.Y(), p.Z()}; }

// Determine if a polygon on `edge` runs in the same direction as `canonical`
// edge nodes (or reversed). Handles both open and closed/periodic edges.
bool is_polygon_reversed(const std::vector<Vec3>& nodes,
                         const std::vector<std::uint32_t>& canonical,
                         const std::vector<Vec3>& poly_pts) {
  const std::size_t n = canonical.size();
  if (n < 2) {
    return false;
  }
  const double d_fwd_end =
      length_sq(poly_pts.front() - nodes[canonical.front()]) +
      length_sq(poly_pts.back() - nodes[canonical.back()]);
  const double d_rev_end =
      length_sq(poly_pts.front() - nodes[canonical.back()]) +
      length_sq(poly_pts.back() - nodes[canonical.front()]);
  if (std::abs(d_fwd_end - d_rev_end) > 1e-18) {
    return d_rev_end < d_fwd_end;
  }
  // Closed edge (front == back): compare the second interior point.
  if (n >= 3) {
    const double d_fwd_mid = length_sq(poly_pts[1] - nodes[canonical[1]]);
    const double d_rev_mid = length_sq(poly_pts[1] - nodes[canonical[n - 2]]);
    return d_rev_mid < d_fwd_mid;
  }
  return false;
}

// Snap edge endpoints to global TopoDS_Vertex nodes using proximity matching.
std::pair<std::uint32_t, std::uint32_t> resolve_edge_endpoints(
    const TopoDS_Edge& edge,
    const TopTools_IndexedMapOfShape& vertex_map,
    const std::vector<std::uint32_t>& vertex_node,
    const std::vector<Vec3>& nodes,
    const std::vector<Vec3>& poly_pts) {
  if (poly_pts.empty()) return {kUnmapped, kUnmapped};
  TopoDS_Vertex vf, vl;
  TopExp::Vertices(edge, vf, vl);
  const int v_first = vf.IsNull() ? 0 : vertex_map.FindIndex(vf);
  const int v_last = vl.IsNull() ? 0 : vertex_map.FindIndex(vl);
  if (v_first > 0 && v_last > 0) {
    const Vec3 pf = nodes[vertex_node[v_first]];
    const Vec3 pl = nodes[vertex_node[v_last]];
    const double d_same = length_sq(poly_pts.front() - pf) + length_sq(poly_pts.back() - pl);
    const double d_swap = length_sq(poly_pts.front() - pl) + length_sq(poly_pts.back() - pf);
    return (d_same <= d_swap)
               ? std::make_pair(vertex_node[v_first], vertex_node[v_last])
               : std::make_pair(vertex_node[v_last], vertex_node[v_first]);
  }
  return {kUnmapped, kUnmapped};
}

// Recover any faces left untriangulated after primary BRepMesh pass using Delabella + relaxed fallbacks.
void recover_missing_face_triangulations(const TopTools_IndexedMapOfShape& face_map,
                                         const IMeshTools_Parameters& base_params) {
  for (int fi = 1; fi <= face_map.Extent(); ++fi) {
    const TopoDS_Face face = TopoDS::Face(face_map(fi));
    TopLoc_Location loc;
    Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
    if (!tri.IsNull() && tri->NbTriangles() > 0) continue;

    for (int tier = 0; tier < 2; ++tier) {
      IMeshTools_Parameters fp = base_params;
      fp.InParallel = Standard_False;
      fp.MeshAlgo = IMeshTools_MeshAlgoType_Delabella;
      fp.AdjustMinSize = Standard_True;
      fp.AllowQualityDecrease = Standard_True;
      fp.ControlSurfaceDeflection = Standard_False;
      fp.MinSize = 1e-9;
      if (tier == 1) {
        fp.Deflection = std::max(base_params.Deflection * 10.0, 1e-3);
        fp.Angle = std::max(base_params.Angle, 45.0 * (kPi / 180.0));
      }
      try {
        BRepMesh_IncrementalMesh face_mesher(face, fp);
        (void)face_mesher;
      } catch (const Standard_Failure&) {
      }
      tri = BRep_Tool::Triangulation(face, loc);
      if (!tri.IsNull() && tri->NbTriangles() > 0) break;
    }
  }
}

}  // namespace

Result<SharedEdgeFacetOutput> facet_occt_shared_edge(
    const TopoDS_Shape& shape,
    const SharedEdgeFacetParams& params,
    const std::vector<std::string>& solid_materials) {
  if (shape.IsNull()) {
    return Result<SharedEdgeFacetOutput>::err(ErrorCode::InvalidArgument,
                                              "Input OCCT shape is null");
  }

  BRepTools::Clean(shape);
  const double ang_deg = std::clamp(params.angular_deflection_deg > 0.0
                                        ? params.angular_deflection_deg
                                        : 15.0,
                                    0.5, 90.0);
  IMeshTools_Parameters imesh;
  imesh.Deflection = std::max(1e-9, params.linear_deflection);
  imesh.Angle = ang_deg * (kPi / 180.0);
  imesh.Relative = params.relative;
  imesh.InParallel = params.parallel;
  imesh.AdjustMinSize = Standard_True;
  if (params.min_mesh_size > 0.0) {
    imesh.MinSize = params.min_mesh_size;
  }

  try {
    BRepMesh_IncrementalMesh mesher(shape, imesh);
    (void)mesher;
  } catch (const Standard_Failure&) {
    BRepTools::Clean(shape);
    IMeshTools_Parameters safe = imesh;
    safe.InParallel = Standard_False;
    safe.MeshAlgo = IMeshTools_MeshAlgoType_Delabella;
    safe.ControlSurfaceDeflection = Standard_False;
    safe.AllowQualityDecrease = Standard_True;
    try {
      BRepMesh_IncrementalMesh safe_mesher(shape, safe);
      (void)safe_mesher;
    } catch (const Standard_Failure& ex) {
      return Result<SharedEdgeFacetOutput>::err(
          ErrorCode::FacetingError,
          std::string("OCCT BRepMesh failed: ") +
              (ex.GetMessageString() ? ex.GetMessageString() : "unknown error"));
    }
  }

  TopTools_IndexedMapOfShape solid_map;
  TopTools_IndexedMapOfShape face_map;
  TopTools_IndexedMapOfShape edge_map;
  TopTools_IndexedMapOfShape vertex_map;
  TopExp::MapShapes(shape, TopAbs_SOLID, solid_map);
  TopExp::MapShapes(shape, TopAbs_FACE, face_map);
  TopExp::MapShapes(shape, TopAbs_EDGE, edge_map);
  TopExp::MapShapes(shape, TopAbs_VERTEX, vertex_map);

  if (solid_map.Extent() == 0 || face_map.Extent() == 0) {
    return Result<SharedEdgeFacetOutput>::err(
        ErrorCode::FacetingError, "Shape contains no solids or faces");
  }

  recover_missing_face_triangulations(face_map, imesh);

  SharedEdgeFacetOutput out;
  FacetModel& model = out.model;
  model.faceting_tol = imesh.Deflection;

  // 1. Allocate 1 global node per TopoDS_Vertex.
  std::vector<std::uint32_t> vertex_node(vertex_map.Extent() + 1, kUnmapped);
  for (int vi = 1; vi <= vertex_map.Extent(); ++vi) {
    const TopoDS_Vertex v = TopoDS::Vertex(vertex_map(vi));
    vertex_node[vi] = static_cast<std::uint32_t>(model.nodes.size());
    model.nodes.push_back(to_vec3(BRep_Tool::Pnt(v)));
  }

  // 2. Create volumes and determine each face's forward/reverse owning solids.
  model.volumes.resize(static_cast<std::size_t>(solid_map.Extent()));
  model.surfaces.resize(static_cast<std::size_t>(face_map.Extent()));
  for (int fi = 1; fi <= face_map.Extent(); ++fi) {
    model.surfaces[fi - 1].global_id = static_cast<std::uint32_t>(fi);
  }

  for (int si = 1; si <= solid_map.Extent(); ++si) {
    FacetVolume& vol = model.volumes[si - 1];
    vol.global_id = static_cast<std::uint32_t>(si);
    vol.name = "Volume_" + std::to_string(si);
    if (static_cast<std::size_t>(si - 1) < solid_materials.size()) {
      vol.material = solid_materials[si - 1];
    }

    // Track faces already registered on this solid (avoid duplicates).
    std::unordered_set<int> seen_faces;
    for (TopExp_Explorer fexp(solid_map(si), TopAbs_FACE); fexp.More(); fexp.Next()) {
      const TopoDS_Face f_in_solid = TopoDS::Face(fexp.Current());
      const int fi = face_map.FindIndex(f_in_solid);
      if (fi <= 0 || !seen_faces.insert(fi).second) {
        continue;
      }
      const TopoDS_Face canon_face = TopoDS::Face(face_map(fi));
      const bool same_orient = (f_in_solid.Orientation() == canon_face.Orientation());
      FacetSurface& surf = model.surfaces[fi - 1];
      if (same_orient) {
        if (surf.fwd_vol < 0) surf.fwd_vol = si - 1;
        else if (surf.rev_vol < 0 && surf.fwd_vol != si - 1) surf.rev_vol = si - 1;
      } else {
        if (surf.rev_vol < 0) surf.rev_vol = si - 1;
        else if (surf.fwd_vol < 0 && surf.rev_vol != si - 1) surf.fwd_vol = si - 1;
      }
      vol.surf_indices.push_back(static_cast<std::uint32_t>(fi - 1));
    }
  }

  // 3. Extract triangles per canonical face, sharing edge & vertex nodes.
  std::vector<std::vector<std::uint32_t>> edge_nodes(edge_map.Extent() + 1);

  for (int fi = 1; fi <= face_map.Extent(); ++fi) {
    const TopoDS_Face face = TopoDS::Face(face_map(fi));
    TopLoc_Location loc;
    Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
    if (tri.IsNull() || tri->NbTriangles() == 0) {
      continue;
    }

    const gp_Trsf tr = loc.Transformation();
    const int nb_nodes = tri->NbNodes();
    std::vector<std::uint32_t> local_to_global(nb_nodes + 1, kUnmapped);

    // Map all boundary nodes through each edge's PolygonOnTriangulation.
    for (TopExp_Explorer eexp(face, TopAbs_EDGE); eexp.More(); eexp.Next()) {
      const TopoDS_Edge edge = TopoDS::Edge(eexp.Current());
      const int ei = edge_map.FindIndex(edge);
      if (ei <= 0) {
        continue;
      }
      Handle(Poly_PolygonOnTriangulation) poly =
          BRep_Tool::PolygonOnTriangulation(edge, tri, loc);
      if (poly.IsNull() || poly->NbNodes() == 0) {
        continue;
      }

      const TColStd_Array1OfInteger& pnodes = poly->Nodes();
      const std::size_t n = static_cast<std::size_t>(pnodes.Length());

      // Degenerated edge (e.g., sphere pole): collapse all its nodes to its vertex.
      if (BRep_Tool::Degenerated(edge)) {
        TopoDS_Vertex vf, vl;
        TopExp::Vertices(edge, vf, vl);
        const int vi = vf.IsNull() ? 0 : vertex_map.FindIndex(vf);
        if (vi > 0) {
          for (Standard_Integer k = pnodes.Lower(); k <= pnodes.Upper(); ++k) {
            local_to_global[pnodes.Value(k)] = vertex_node[vi];
          }
        }
        continue;
      }

      std::vector<Vec3> poly_pts(n);
      for (std::size_t k = 0; k < n; ++k) {
        const int ln = pnodes.Value(pnodes.Lower() + static_cast<int>(k));
        poly_pts[k] = to_vec3(tri->Node(ln).Transformed(tr));
      }

      auto& canon = edge_nodes[ei];
      if (canon.empty()) {
        // First face to visit this edge defines its canonical node list.
        canon.resize(n);
        const auto [g_front, g_back] =
            resolve_edge_endpoints(edge, vertex_map, vertex_node, model.nodes, poly_pts);

        for (std::size_t k = 0; k < n; ++k) {
          if (k == 0 && g_front != kUnmapped) {
            canon[k] = g_front;
          } else if (k + 1 == n && g_back != kUnmapped) {
            canon[k] = g_back;
          } else {
            canon[k] = static_cast<std::uint32_t>(model.nodes.size());
            model.nodes.push_back(poly_pts[k]);
          }
          const int ln = pnodes.Value(pnodes.Lower() + static_cast<int>(k));
          local_to_global[ln] = canon[k];
        }
      } else if (canon.size() == n) {
        const bool rev = is_polygon_reversed(model.nodes, canon, poly_pts);
        for (std::size_t k = 0; k < n; ++k) {
          const int ln = pnodes.Value(pnodes.Lower() + static_cast<int>(k));
          local_to_global[ln] = rev ? canon[n - 1 - k] : canon[k];
        }
      } else {
        ++out.edge_mismatches;
        // Even on mismatched node count, snap endpoints and any coincident nodes to canon.
        const auto [g_front, g_back] =
            resolve_edge_endpoints(edge, vertex_map, vertex_node, model.nodes, poly_pts);
        const double snap_tol = std::max(1e-7, imesh.Deflection * 0.1);
        const double snap_tol2 = snap_tol * snap_tol;
        for (std::size_t k = 0; k < n; ++k) {
          const int ln = pnodes.Value(pnodes.Lower() + static_cast<int>(k));
          if (k == 0 && g_front != kUnmapped) {
            local_to_global[ln] = g_front;
          } else if (k + 1 == n && g_back != kUnmapped) {
            local_to_global[ln] = g_back;
          } else {
            for (std::uint32_t cn : canon) {
              if (length_sq(poly_pts[k] - model.nodes[cn]) <= snap_tol2) {
                local_to_global[ln] = cn;
                break;
              }
            }
          }
        }
      }
    }

    // Allocate global nodes for interior face vertices.
    for (int ln = 1; ln <= nb_nodes; ++ln) {
      if (local_to_global[ln] == kUnmapped) {
        local_to_global[ln] = static_cast<std::uint32_t>(model.nodes.size());
        model.nodes.push_back(to_vec3(tri->Node(ln).Transformed(tr)));
      }
    }

    // Emit triangles with canonical face winding.
    const bool reversed = (face.Orientation() == TopAbs_REVERSED);
    auto& tris = model.surfaces[fi - 1].tris;
    tris.reserve(static_cast<std::size_t>(tri->NbTriangles()));
    for (int ti = 1; ti <= tri->NbTriangles(); ++ti) {
      Standard_Integer i0 = 0, i1 = 0, i2 = 0;
      tri->Triangle(ti).Get(i0, i1, i2);
      if (reversed) {
        std::swap(i1, i2);
      }
      const std::uint32_t a = local_to_global[i0];
      const std::uint32_t b = local_to_global[i1];
      const std::uint32_t c = local_to_global[i2];
      if (a != b && b != c && c != a) {
        tris.push_back({a, b, c});
      }
    }
  }

  return Result<SharedEdgeFacetOutput>::ok(std::move(out));
}

}  // namespace cad2dagmc
