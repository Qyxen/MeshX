// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Ax2.hxx>
#include <gp_Pnt.hxx>

#include <cmath>

#include "cad2dagmc/geom/imprint.hpp"
#include "cad2dagmc/geom/model.hpp"

using namespace cad2dagmc;
using namespace cad2dagmc::geom;

namespace {
Model make_two_solid_model(const TopoDS_Shape& a, const TopoDS_Shape& b) {
  BRep_Builder builder;
  TopoDS_Compound comp;
  builder.MakeCompound(comp);
  builder.Add(comp, a);
  builder.Add(comp, b);
  Model m;
  (void)m.set_shape(comp);
  m.volumes_mut()[0].name = "vol_A";
  m.volumes_mut()[0].material = "steel";
  m.volumes_mut()[1].name = "vol_B";
  m.volumes_mut()[1].material = "water";
  return m;
}
}  // namespace

C2D_TEST("Phase 4.1 & 4.2: Two touching cubes merge 1 shared face and keep IDs") {
  TopoDS_Shape a = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2.0, 2.0, 2.0).Shape();
  TopoDS_Shape b = BRepPrimAPI_MakeBox(gp_Pnt(2, 0, 0), 2.0, 2.0, 2.0).Shape();
  Model m = make_two_solid_model(a, b);
  const VolumeId id_a = m.volumes()[0].id;
  const VolumeId id_b = m.volumes()[1].id;

  auto res = imprint_and_merge(m);
  C2D_REQUIRE(res.is_ok());
  const ImprintReport& rep = res.value();
  C2D_CHECK(rep.volumes_out == 2);
  C2D_CHECK(rep.shared_surfaces == 1);
  C2D_CHECK(m.surfaces().size() == 11);  // 6 + 6 - 1 shared face
  C2D_CHECK(rep.overlaps.empty());
  C2D_CHECK(rep.near_miss_gaps.empty());

  C2D_REQUIRE(m.find_volume(id_a) != nullptr && m.find_volume(id_b) != nullptr);
  C2D_CHECK(m.find_volume(id_a)->material == "steel");
  C2D_CHECK(m.find_volume(id_b)->material == "water");
}

C2D_TEST("Phase 4.7: Concentric cylinder-in-cube merges curved interface") {
  TopoDS_Shape cube = BRepPrimAPI_MakeBox(gp_Pnt(-5, -5, -5), 10.0, 10.0, 10.0).Shape();
  TopoDS_Shape cyl =
      BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -5), gp_Dir(0, 0, 1)), 2.0, 10.0)
          .Shape();
  // Cylinder has higher priority (index 0), so it cuts a hole through the cube.
  Model m = make_two_solid_model(cyl, cube);

  ImprintOptions opts;
  opts.overlaps = OverlapPolicy::Priority;
  auto res = imprint_and_merge(m, opts);
  C2D_REQUIRE(res.is_ok());
  C2D_CHECK(res.value().volumes_out == 2);
  C2D_CHECK(res.value().shared_surfaces >= 1);
}

C2D_TEST("Phase 4.3: 20% overlap policies (Error, Priority, Split)") {
  TopoDS_Shape a = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 10.0, 10.0, 10.0).Shape();
  TopoDS_Shape b = BRepPrimAPI_MakeBox(gp_Pnt(8, 0, 0), 10.0, 10.0, 10.0).Shape();

  // 1. Default Error policy rejects the overlap
  {
    Model m = make_two_solid_model(a, b);
    auto ovs = detect_overlaps(m);
    C2D_REQUIRE(ovs.size() == 1);
    C2D_APPROX(ovs[0].overlap_volume, 200.0, 1e-4);

    ImprintOptions opts;
    opts.overlaps = OverlapPolicy::Error;
    C2D_CHECK(imprint_and_merge(m, opts).is_err());
  }

  // 2. Priority policy: vol_A keeps 1000, vol_B cut to 800, 1 shared face
  {
    Model m = make_two_solid_model(a, b);
    ImprintOptions opts;
    opts.overlaps = OverlapPolicy::Priority;
    auto res = imprint_and_merge(m, opts);
    C2D_REQUIRE(res.is_ok());
    C2D_REQUIRE(m.volumes().size() == 2);
    C2D_CHECK(res.value().shared_surfaces == 1);
    C2D_APPROX(m.volumes()[0].volume + m.volumes()[1].volume, 1800.0, 1e-4);
  }

  // 3. Split policy: 3 non-overlapping volumes (800, 200, 800)
  {
    Model m = make_two_solid_model(a, b);
    ImprintOptions opts;
    opts.overlaps = OverlapPolicy::Split;
    auto res = imprint_and_merge(m, opts);
    C2D_REQUIRE(res.is_ok());
    C2D_CHECK(m.volumes().size() == 3);
    C2D_CHECK(res.value().shared_surfaces == 2);
  }
}

C2D_TEST("Phase 4.4 & 4.5: 1e-5 gap is reported as a near-miss interface") {
  TopoDS_Shape a = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2.0, 2.0, 2.0).Shape();
  TopoDS_Shape b = BRepPrimAPI_MakeBox(gp_Pnt(2.0 + 1e-5, 0, 0), 2.0, 2.0, 2.0).Shape();
  Model m = make_two_solid_model(a, b);

  ImprintOptions opts;
  opts.fuzzy = 1e-7;
  opts.gap_tol = 1e-4;
  auto res = imprint_and_merge(m, opts);
  C2D_REQUIRE(res.is_ok());
  C2D_CHECK(res.value().shared_surfaces == 0);
  C2D_REQUIRE(!res.value().near_miss_gaps.empty());
  C2D_APPROX(res.value().near_miss_gaps.front().distance, 1e-5, 1e-7);
}
