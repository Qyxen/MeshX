// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BOPAlgo_Builder.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRep_Builder.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <cmath>
#include <filesystem>

#include "cad2dagmc/geom/model.hpp"
#include "cad2dagmc/geom/persistence.hpp"
#include "cad2dagmc/geom/progress_bridge.hpp"
#include "cad2dagmc/geom/queries.hpp"
#include "cad2dagmc/geom/tolerance.hpp"

using namespace cad2dagmc;
using namespace cad2dagmc::geom;

C2D_TEST("Phase 2.1: OCCT Model topology counts, mass properties, and surface kinds") {
  BRep_Builder builder;
  TopoDS_Compound comp;
  builder.MakeCompound(comp);
  builder.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2.0, 3.0, 4.0).Shape());
  builder.Add(comp, BRepPrimAPI_MakeSphere(gp_Pnt(10, 0, 0), 1.5).Shape());

  Model model(LengthUnit::Centimeter);
  C2D_REQUIRE(model.set_shape(comp, LengthUnit::Centimeter, "test.step").is_ok());
  C2D_REQUIRE(model.volumes().size() == 2);
  C2D_CHECK(model.surfaces().size() == 7);  // 6 box faces + 1 sphere face

  C2D_APPROX(model.volumes()[0].volume, 24.0, 1e-6);
  const double sphere_v = (4.0 / 3.0) * 3.14159265358979323846 * 1.5 * 1.5 * 1.5;
  C2D_APPROX(model.volumes()[1].volume, sphere_v, 1e-5);

  int planes = 0, spheres = 0;
  for (const auto& s : model.surfaces()) {
    if (s.kind == SurfaceKind::Plane) ++planes;
    if (s.kind == SurfaceKind::Sphere) ++spheres;
  }
  C2D_CHECK(planes == 6);
  C2D_CHECK(spheres == 1);
}

C2D_TEST("Phase 2.2: Units scaling mm -> cm") {
  // 100 mm cube = 10 cm cube -> volume = 1000 cm^3.
  TopoDS_Shape box_mm = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 100.0, 100.0, 100.0).Shape();
  Model model(LengthUnit::Centimeter);
  C2D_REQUIRE(model.set_shape(box_mm, LengthUnit::Millimeter).is_ok());
  C2D_APPROX(model.unit_scale(), 0.1, 1e-12);
  C2D_APPROX(model.volumes()[0].volume, 1000.0, 1e-6);
  C2D_APPROX(model.bbox().extent().x, 10.0, 1e-5);
}

C2D_TEST("Phase 2.3: ToleranceContext scales cleanly across 1e-6..1e6") {
  const ToleranceContext tiny = auto_tolerances(1e-6);
  const ToleranceContext huge = auto_tolerances(1e6);
  C2D_CHECK(tiny.fuzzy > 0.0 && tiny.fuzzy < huge.fuzzy);
  C2D_CHECK(tiny.deflection > 0.0 && tiny.deflection < huge.deflection);
}

C2D_TEST("Phase 2.1: Persistent IDs and materials survive BOPAlgo_Builder fuse") {
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(-5, -5, -5), 10.0, 10.0, 10.0).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(-2, -2, -2), 4.0, 4.0, 4.0).Shape());

  Model model(LengthUnit::Centimeter);
  C2D_REQUIRE(model.set_shape(comp).is_ok());
  model.volumes_mut()[0].name = "shield_box";
  model.volumes_mut()[0].material = "steel";
  model.volumes_mut()[1].name = "fuel_box";
  model.volumes_mut()[1].material = "UO2";
  const VolumeId id0 = model.volumes()[0].id;
  const VolumeId id1 = model.volumes()[1].id;

  TopTools_ListOfShape args;
  for (int i = 1; i <= model.solid_map().Extent(); ++i) {
    args.Append(model.solid_map()(i));
  }
  BOPAlgo_Builder bop;
  bop.SetArguments(args);
  bop.SetNonDestructive(Standard_True);
  bop.SetRunParallel(Standard_True);
  bop.Perform();
  C2D_REQUIRE(!bop.HasErrors());

  C2D_REQUIRE(model.apply_operation(bop.Shape(), bop.History()).is_ok());
  C2D_REQUIRE(model.volumes().size() == 2);

  const VolumeInfo* v0 = model.find_volume(id0);
  const VolumeInfo* v1 = model.find_volume(id1);
  C2D_REQUIRE(v0 != nullptr && v1 != nullptr);
  C2D_CHECK(v0->name == "shield_box" && v0->material == "steel");
  C2D_CHECK(v1->name == "fuel_box" && v1->material == "UO2");
  C2D_APPROX(v0->volume, 936.0, 1e-6);
  C2D_APPROX(v1->volume, 64.0, 1e-6);
}

C2D_TEST("Phase 2.4: Adjacency, point classification, distance, and selection") {
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2.0, 2.0, 2.0).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(5, 0, 0), 2.0, 2.0, 2.0).Shape());

  Model model;
  C2D_REQUIRE(model.set_shape(comp).is_ok());
  model.volumes_mut()[0].name = "breeder_left";
  model.volumes_mut()[0].color = {0.8f, 0.2f, 0.2f};
  model.volumes_mut()[1].name = "shield_right";
  model.volumes_mut()[1].color = {0.2f, 0.2f, 0.8f};

  const VolumeId v0 = model.volumes()[0].id;
  const VolumeId v1 = model.volumes()[1].id;
  C2D_CHECK(surfaces_of_volume(model, v0).size() == 6);
  C2D_APPROX(min_volume_distance(model, v0, v1), 3.0, 1e-9);

  auto in_left = classify_point(model, {1.0, 1.0, 1.0});
  C2D_REQUIRE(in_left.size() == 1);
  C2D_CHECK(in_left[0] == v0);
  C2D_CHECK(classify_point(model, {3.5, 1.0, 1.0}).empty());

  auto glob_hits = select_volumes_by_glob(model, "breeder*");
  C2D_REQUIRE(glob_hits.size() == 1 && glob_hits[0] == v0);
  auto re_hits = select_volumes_by_regex(model, ".*right$");
  C2D_REQUIRE(re_hits.size() == 1 && re_hits[0] == v1);
  auto color_hits = select_volumes_by_color(model, {0.2f, 0.2f, 0.8f});
  C2D_REQUIRE(color_hits.size() == 1 && color_hits[0] == v1);
}

C2D_TEST("Phase 2.5 & 2.6: Project persistence round-trip and progress bridge") {
  TopoDS_Shape cyl = BRepPrimAPI_MakeCylinder(2.0, 5.0).Shape();
  Model model(LengthUnit::Centimeter);
  C2D_REQUIRE(model.set_shape(cyl, LengthUnit::Centimeter, "cyl.step").is_ok());
  model.volumes_mut()[0].name = "pin_fuel";
  model.volumes_mut()[0].material = "UO2";
  model.volumes_mut()[0].color = {0.9f, 0.4f, 0.1f};

  const auto tmp_dir =
      std::filesystem::temp_directory_path() / "cad2dagmc_test_proj.cad2dagmc";
  std::filesystem::remove_all(tmp_dir);
  C2D_REQUIRE(save_model_project(model, tmp_dir.string()).is_ok());

  auto loaded = load_model_project(tmp_dir.string());
  C2D_REQUIRE(loaded.is_ok());
  const Model& m2 = loaded.value();
  C2D_REQUIRE(m2.volumes().size() == 1);
  C2D_CHECK(m2.surfaces().size() == model.surfaces().size());
  C2D_CHECK(m2.volumes()[0].name == "pin_fuel");
  C2D_CHECK(m2.volumes()[0].material == "UO2");
  C2D_APPROX(m2.volumes()[0].volume, model.volumes()[0].volume, 1e-6);
  std::filesystem::remove_all(tmp_dir);

  // Progress bridge cancellation check
  CancelToken token;
  bool got_cb = false;
  Handle(OcctProgressBridge) bridge = new OcctProgressBridge(
      [&](double, std::string_view) { got_cb = true; }, token);
  C2D_CHECK(!bridge->UserBreak());
  token.cancel();
  C2D_CHECK(bridge->UserBreak());
  (void)got_cb;
}
