// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/facet/shared_edge_facet.hpp"

#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepTools.hxx>
#include <BRep_Tool.hxx>
#include <IMeshTools_Parameters.hxx>
#include <Poly_PolygonOnTriangulation.hxx>
#include <Poly_Triangulation.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>

#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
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
  const double ang_rad = params.angular_deflection_deg * (kPi / 180.0);
  IMeshTools_Parameters imesh;
  imesh.Deflection = params.linear_deflection;
  imesh.Angle = ang_rad;
  imesh.Relative = params.relative;
  imesh.InParallel = params.parallel;
  if (params.min_mesh_size > 0.0) {
    imesh.MinSize = params.min_mesh_size;
  }
  BRepMesh_IncrementalMesh mesher(shape, imesh);
  (void)mesher;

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

  SharedEdgeFacetOutput out;
  FacetModel& model = out.model;
  model.faceting_tol = params.linear_deflection;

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
    for (TopExp_Explorer fexp(solid_map(si), TopAbs_FACE); fexp.More(); fexp.Next()) {
      const TopoDS_Face f_in_solid = TopoDS::Face(fexp.Current());
      const int fi = face_map.FindIndex(f_in_solid);
      if (fi <= 0) {
        continue;
      }
      const TopoDS_Face canon_face = TopoDS::Face(face_map(fi));
      const bool same_orient = (f_in_solid.Orientation() == canon_face.Orientation());
      FacetSurface& surf = model.surfaces[fi - 1];
      if (same_orient) {
        surf.fwd_vol = si - 1;
      } else {
        surf.rev_vol = si - 1;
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
        TopoDS_Vertex vf, vl;
        TopExp::Vertices(edge, vf, vl);
        const int v_first = vf.IsNull() ? 0 : vertex_map.FindIndex(vf);
        const int v_last = vl.IsNull() ? 0 : vertex_map.FindIndex(vl);

        // Snap endpoints to their TopoDS_Vertex global nodes.
        std::uint32_t g_front = kUnmapped;
        std::uint32_t g_back = kUnmapped;
        if (v_first > 0 && v_last > 0) {
          const Vec3 pf = model.nodes[vertex_node[v_first]];
          const Vec3 pl = model.nodes[vertex_node[v_last]];
          const double d_same =
              length_sq(poly_pts.front() - pf) + length_sq(poly_pts.back() - pl);
          const double d_swap =
              length_sq(poly_pts.front() - pl) + length_sq(poly_pts.back() - pf);
          g_front = (d_same <= d_swap) ? vertex_node[v_first] : vertex_node[v_last];
          g_back = (d_same <= d_swap) ? vertex_node[v_last] : vertex_node[v_first];
        }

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
