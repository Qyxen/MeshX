// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Ax2.hxx>
#include <gp_Pnt.hxx>

#include <cmath>
#include <filesystem>

#include "meshx/dagmc/dagmc_model.hpp"
#include "meshx/dagmc/h5m_reader.hpp"
#include "meshx/dagmc/h5m_writer.hpp"
#include "meshx/dagmc/materials.hpp"
#include "meshx/facet/faceting.hpp"
#include "meshx/geom/healer.hpp"
#include "meshx/geom/imprint.hpp"
#include "meshx/geom/model.hpp"
#include "meshx/verify/verify.hpp"

using namespace meshx;

namespace {
constexpr double kPi = 3.14159265358979323846;

verify::VerifyReport run_full_pipeline(geom::Model& gm,
                                       geom::OverlapPolicy overlap_policy,
                                       const FacetingSpec& fspec,
                                       bool add_gy = false) {
  auto hres = geom::heal_model(gm);
  MESHX_CHECK(hres.is_ok());

  geom::ImprintOptions iopts;
  iopts.overlaps = overlap_policy;
  auto ires = geom::imprint_and_merge(gm, iopts);
  MESHX_CHECK(ires.is_ok());

  auto fres = facet_geom_model(gm, fspec);
  MESHX_CHECK(fres.is_ok());
  FacetModel fm = std::move(fres.value().model);
  if (add_gy) {
    MESHX_CHECK(add_graveyard(fm).is_ok());
  }

  DagmcModel dm = make_dagmc_model(std::move(fm));
  return verify::verify_dagmc_model(dm, {500, 300, 42, true, {}, {}});
}
}  // namespace

MESHX_TEST("Phase 12.1: Concentric cylinders (shared curved seam interface)") {
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeCylinder(2.0, 10.0).Shape());
  b.Add(comp, BRepPrimAPI_MakeCylinder(4.0, 10.0).Shape());

  geom::Model gm;
  MESHX_REQUIRE(gm.set_shape(comp).is_ok());
  gm.volumes_mut()[0].material = "fuel";
  gm.volumes_mut()[1].material = "clad";

  auto rep = run_full_pipeline(gm, geom::OverlapPolicy::Priority,
                               make_faceting_spec(FacetPreset::Medium, gm.bbox().diagonal()));
  MESHX_CHECK(rep.passed);
  MESHX_CHECK(rep.watertight);
  MESHX_CHECK(rep.total_volumes == 2);
  MESHX_APPROX(rep.volumes[0].signed_volume + rep.volumes[1].signed_volume,
             kPi * 16.0 * 10.0, 2.0);
}

MESHX_TEST("Phase 12.2: Torus analytic volume convergence") {
  geom::Model gm;
  MESHX_REQUIRE(gm.set_shape(BRepPrimAPI_MakeTorus(5.0, 1.5).Shape()).is_ok());
  gm.volumes_mut()[0].material = "plasma";

  const double exact_vol = 2.0 * kPi * kPi * 5.0 * 1.5 * 1.5;
  auto rep = run_full_pipeline(gm, geom::OverlapPolicy::Error,
                               make_faceting_spec(FacetPreset::Fine, gm.bbox().diagonal()));
  MESHX_CHECK(rep.passed);
  MESHX_CHECK(rep.watertight);
  MESHX_APPROX(rep.volumes[0].signed_volume, exact_vol, exact_vol * 0.01);
}

MESHX_TEST("Phase 12.7: 3x3 fission-pin lattice cell with reflecting plane BCs") {
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  // 9 fuel pins (higher priority) inside a 9x9x10 moderator block
  for (int ix = 0; ix < 3; ++ix) {
    for (int iy = 0; iy < 3; ++iy) {
      const gp_Pnt base(1.5 + ix * 3.0, 1.5 + iy * 3.0, 0.0);
      b.Add(comp, BRepPrimAPI_MakeCylinder(gp_Ax2(base, gp_Dir(0, 0, 1)), 0.8, 10.0).Shape());
    }
  }
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 9.0, 9.0, 10.0).Shape());

  geom::Model gm;
  MESHX_REQUIRE(gm.set_shape(comp).is_ok());
  for (std::size_t i = 0; i < 9; ++i) {
    gm.volumes_mut()[i].name = "fuel_pin_" + std::to_string(i + 1);
    gm.volumes_mut()[i].material = "UO2";
  }
  gm.volumes_mut()[9].name = "moderator";
  gm.volumes_mut()[9].material = "water";

  geom::ImprintOptions iopts;
  iopts.overlaps = geom::OverlapPolicy::Priority;
  MESHX_REQUIRE(geom::imprint_and_merge(gm, iopts).is_ok());

  // Assign reflecting BCs on x=0, x=9, y=0, y=9
  MESHX_CHECK(assign_bc_by_plane(gm, {0, 0, 0}, {1, 0, 0}, BoundaryKind::Reflecting) >= 1);
  MESHX_CHECK(assign_bc_by_plane(gm, {9, 0, 0}, {1, 0, 0}, BoundaryKind::Reflecting) >= 1);
  MESHX_CHECK(assign_bc_by_plane(gm, {0, 0, 0}, {0, 1, 0}, BoundaryKind::Reflecting) >= 1);
  MESHX_CHECK(assign_bc_by_plane(gm, {0, 9, 0}, {0, 1, 0}, BoundaryKind::Reflecting) >= 1);
  MESHX_CHECK(validate_boundary_conditions(gm).is_ok());

  auto fres = facet_geom_model(gm, make_faceting_spec(FacetPreset::Medium, gm.bbox().diagonal()));
  MESHX_REQUIRE(fres.is_ok());
  DagmcModel dm = make_dagmc_model(std::move(fres.value().model));
  auto rep = verify::verify_dagmc_model(dm, {300, 200, 42, true, {}, {}});
  MESHX_CHECK(rep.passed);
  MESHX_CHECK(rep.watertight);
  MESHX_CHECK(rep.total_volumes == 10);
}

MESHX_TEST("Phase 12.7: Multi-layer fusion blanket model with graveyard") {
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  // 4 nested concentric boxes: plasma, first_wall, breeder, shield
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(-2, -2, -2), 4, 4, 4).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(-3, -3, -3), 6, 6, 6).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(-6, -6, -6), 12, 12, 12).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(-8, -8, -8), 16, 16, 16).Shape());

  geom::Model gm;
  MESHX_REQUIRE(gm.set_shape(comp).is_ok());
  gm.volumes_mut()[0].material = "plasma";
  gm.volumes_mut()[1].material = "tungsten";
  gm.volumes_mut()[2].material = "Li4SiO4";
  gm.volumes_mut()[3].material = "EUROFER97";

  auto rep = run_full_pipeline(gm, geom::OverlapPolicy::Priority,
                               make_faceting_spec(FacetPreset::Medium, gm.bbox().diagonal()),
                               /*add_gy=*/true);
  MESHX_CHECK(rep.passed);
  MESHX_CHECK(rep.watertight);
  MESHX_CHECK(rep.total_volumes == 5);  // 4 layers + graveyard
}

MESHX_TEST("Phase 12.5: Extreme scale robustness (1e-4 and 1e4 models)") {
  for (double scale : {1e-4, 1e4}) {
    geom::Model gm;
    MESHX_REQUIRE(gm.set_shape(BRepPrimAPI_MakeBox(scale, scale, scale).Shape()).is_ok());
    gm.volumes_mut()[0].material = "steel";
    auto rep = run_full_pipeline(gm, geom::OverlapPolicy::Error,
                                 make_faceting_spec(FacetPreset::Medium, gm.bbox().diagonal()));
    MESHX_CHECK(rep.passed);
  MESHX_CHECK(rep.watertight);
  }
}
