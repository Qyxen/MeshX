// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BOPAlgo_Builder.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
#include <TopTools_ListOfShape.hxx>
#include <gp_Ax2.hxx>
#include <gp_Pnt.hxx>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "meshx/dagmc/dagmc_model.hpp"
#include "meshx/dagmc/h5m_writer.hpp"
#include "meshx/facet/shared_edge_facet.hpp"

using namespace meshx;

namespace {

constexpr double kPi = 3.14159265358979323846;

TopoDS_Shape general_fuse(const std::vector<TopoDS_Shape>& solids) {
  TopTools_ListOfShape args;
  for (const auto& s : solids) {
    args.Append(s);
  }
  BOPAlgo_Builder builder;
  builder.SetArguments(args);
  builder.SetRunParallel(Standard_True);
  builder.SetNonDestructive(Standard_True);
  builder.Perform();
  return builder.Shape();
}

}  // namespace

MESHX_TEST("Phase 1.3: cube-in-cube shared-edge watertight + H5M write") {
  TopoDS_Shape outer = BRepPrimAPI_MakeBox(gp_Pnt(-5, -5, -5), 10.0, 10.0, 10.0).Shape();
  TopoDS_Shape inner = BRepPrimAPI_MakeBox(gp_Pnt(-2, -2, -2), 4.0, 4.0, 4.0).Shape();
  TopoDS_Shape fused = general_fuse({outer, inner});

  SharedEdgeFacetParams params;
  params.linear_deflection = 0.05;
  params.angular_deflection_deg = 15.0;

  auto res = facet_occt_shared_edge(fused, params, {"shield", "fuel"});
  MESHX_REQUIRE(res.is_ok());
  const auto& out = res.value();
  MESHX_CHECK(out.edge_mismatches == 0);
  MESHX_REQUIRE(out.model.volumes.size() == 2);

  double total_vol = 0.0;
  for (std::uint32_t vi = 0; vi < out.model.volumes.size(); ++vi) {
    const std::size_t open = count_volume_open_edges(out.model, vi);
    const double vol = volume_signed_volume(out.model, vi);
    MESHX_CHECK(open == 0);
    MESHX_CHECK(vol > 0.0);
    total_vol += vol;
  }
  MESHX_APPROX(total_vol, 1000.0, 1e-6);

  Status wst = write_h5m(make_dagmc_model(out.model), "spike_cube_in_cube.h5m");
  MESHX_CHECK(wst.is_ok());
}

MESHX_TEST("Phase 1.5: sphere-in-box shared-edge watertight + H5M write") {
  TopoDS_Shape box = BRepPrimAPI_MakeBox(gp_Pnt(-5, -5, -5), 10.0, 10.0, 10.0).Shape();
  TopoDS_Shape sphere = BRepPrimAPI_MakeSphere(gp_Pnt(0, 0, 0), 3.0).Shape();
  TopoDS_Shape fused = general_fuse({box, sphere});

  SharedEdgeFacetParams params;
  params.linear_deflection = 0.02;
  params.angular_deflection_deg = 10.0;

  auto res = facet_occt_shared_edge(fused, params, {"moderator", "core"});
  MESHX_REQUIRE(res.is_ok());
  const auto& out = res.value();
  MESHX_CHECK(out.edge_mismatches == 0);
  MESHX_REQUIRE(out.model.volumes.size() == 2);

  double total_vol = 0.0;
  for (std::uint32_t vi = 0; vi < out.model.volumes.size(); ++vi) {
    MESHX_CHECK(count_volume_open_edges(out.model, vi) == 0);
    const double vol = volume_signed_volume(out.model, vi);
    MESHX_CHECK(vol > 0.0);
    total_vol += vol;
  }
  // Exact total volume is 1000.0 (sphere + complement inside box).
  MESHX_APPROX(total_vol, 1000.0, 1e-3);

  Status wst = write_h5m(make_dagmc_model(out.model), "spike_sphere_in_box.h5m");
  MESHX_CHECK(wst.is_ok());
}

MESHX_TEST("Phase 1.6: fused torus + cylinder shared-edge zero-weld watertight") {
  TopoDS_Shape torus = BRepPrimAPI_MakeTorus(4.0, 1.0).Shape();
  TopoDS_Shape cyl =
      BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(4.0, 0.0, -3.0), gp_Dir(0, 0, 1)),
                               1.2, 6.0)
          .Shape();
  TopoDS_Shape fused = general_fuse({torus, cyl});

  SharedEdgeFacetParams params;
  params.linear_deflection = 0.02;
  params.angular_deflection_deg = 12.0;

  auto res = facet_occt_shared_edge(fused, params, {"plasma", "vessel", "overlap"});
  MESHX_REQUIRE(res.is_ok());
  const auto& out = res.value();
  std::printf("Torus+Cyl: volumes=%zu, surfaces=%zu, nodes=%zu, mismatches=%zu\n",
              out.model.volumes.size(), out.model.surfaces.size(),
              out.model.nodes.size(), out.edge_mismatches);

  MESHX_CHECK(out.edge_mismatches == 0);
  MESHX_REQUIRE(out.model.volumes.size() >= 3);
  for (std::uint32_t vi = 0; vi < out.model.volumes.size(); ++vi) {
    const std::size_t open = count_volume_open_edges(out.model, vi);
    const double vol = volume_signed_volume(out.model, vi);
    MESHX_CHECK(open == 0);
    MESHX_CHECK(vol > 0.0);
  }

  Status wst = write_h5m(make_dagmc_model(out.model), "spike_torus_cyl.h5m");
  MESHX_CHECK(wst.is_ok());
}
