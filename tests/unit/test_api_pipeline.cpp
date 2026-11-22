// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <STEPControl_Writer.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <filesystem>
#include <fstream>

#include "cad2dagmc/api/project.hpp"

using namespace cad2dagmc::api;

C2D_TEST("Phase 9.1 & 9.2: End-to-end Project facade and Recipe pipeline") {
  const auto tmp = std::filesystem::temp_directory_path();
  const auto step_path = tmp / "cad2dagmc_p9_two_blocks.step";
  const auto h5m_path = tmp / "cad2dagmc_p9_out.h5m";
  const auto vtk_path = tmp / "cad2dagmc_p9_out.vtk";
  const auto rep_path = tmp / "cad2dagmc_p9_report.json";
  const auto recipe_path = tmp / "cad2dagmc_p9_recipe.yaml";

  // Write a two-block touching STEP file (in mm: 20x20x20 mm = 2x2x2 cm each).
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 20, 20, 20).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(20, 0, 0), 20, 20, 20).Shape());
  STEPControl_Writer w;
  w.Transfer(comp, STEPControl_AsIs);
  C2D_REQUIRE(w.Write(step_path.string().c_str()) == IFSelect_RetDone);

  // 1. Project facade end-to-end
  Project p;
  C2D_REQUIRE(p.import_cad(step_path.string()).is_ok());
  C2D_REQUIRE(p.volumes().size() == 2);
  C2D_REQUIRE(p.heal().is_ok());
  C2D_REQUIRE(p.imprint().is_ok());
  C2D_CHECK(p.assign_material({1}, "fuel") == 1);
  C2D_CHECK(p.assign_material({2}, "shield") == 1);
  C2D_CHECK(p.unassigned_volumes().empty());
  p.enable_graveyard(0.20, 0.0, 2.0);
  C2D_REQUIRE(p.facet(0.05, 15.0).is_ok());
  C2D_CHECK(!p.mesh_buffer().triangles.empty());

  auto vres = p.verify(500, 200, true);
  C2D_REQUIRE(vres.is_ok());
  C2D_CHECK(vres.value().passed);
  C2D_CHECK(vres.value().watertight);
  C2D_CHECK(vres.value().total_volumes == 3);  // 2 blocks + graveyard

  C2D_REQUIRE(p.export_dagmc(h5m_path.string(), vtk_path.string(), rep_path.string()).is_ok());
  C2D_CHECK(std::filesystem::exists(h5m_path));
  C2D_CHECK(std::filesystem::exists(vtk_path));
  C2D_CHECK(std::filesystem::exists(rep_path));

  // Verify exported .h5m standalone
  auto hv = verify_h5m_file(h5m_path.string(), 500);
  C2D_REQUIRE(hv.is_ok());
  C2D_CHECK(hv.value().passed && hv.value().watertight);

  // 2. Declarative Recipe file -> run_recipe
  {
    std::ofstream out{recipe_path};
    out << "units: cm\n"
        << "input: " << step_path.string() << "\n"
        << "heal: true\n"
        << "imprint: true\n"
        << "overlaps: error\n"
        << "material: *=steel\n"
        << "graveyard: true\n"
        << "deflection: 0.05\n"
        << "ray_samples: 300\n"
        << "output: " << h5m_path.string() << "\n";
  }
  auto r_loaded = load_recipe_file(recipe_path.string());
  C2D_REQUIRE(r_loaded.is_ok());
  auto r_run = run_recipe(r_loaded.value());
  C2D_REQUIRE(r_run.is_ok());
  C2D_CHECK(r_run.value().watertight);

  std::filesystem::remove(step_path);
  std::filesystem::remove(h5m_path);
  std::filesystem::remove(vtk_path);
  std::filesystem::remove(rep_path);
  std::filesystem::remove(recipe_path);
}

C2D_TEST("Volumetric Tet4 .h5m export via Project facade and reload") {
  if (!is_gmsh_backend_available()) return;
  const auto tmp = std::filesystem::temp_directory_path();
  const auto step_p = tmp / "cad2dagmc_tet_h5m_src.step";
  const auto surf_h5m = tmp / "cad2dagmc_tet_h5m_surf.h5m";
  const auto tet_h5m = tmp / "cad2dagmc_tet_h5m_vol.h5m";

  STEPControl_Writer w;
  w.Transfer(BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 20, 20, 20).Shape(), STEPControl_AsIs);
  C2D_REQUIRE(w.Write(step_p.string().c_str()) == IFSelect_RetDone);

  Project p;
  C2D_REQUIRE(p.import_cad(step_p.string()).is_ok());
  C2D_CHECK(p.assign_material({1}, "steel") == 1);
  C2D_REQUIRE(p.facet(0.0, 15.0, {}, {}, 0.8, 1.2, "gmsh", true, 5, 10).is_ok());
  C2D_REQUIRE(p.tetrahedra_count() > 0);
  C2D_REQUIRE(p.export_dagmc(surf_h5m.string(), "", "", "", tet_h5m.string()).is_ok());

  Project p_surf, p_vol;
  C2D_REQUIRE(p_surf.import_cad(surf_h5m.string()).is_ok());
  C2D_CHECK(p_surf.tetrahedra_count() == 0);
  C2D_REQUIRE(p_vol.import_cad(tet_h5m.string()).is_ok());
  C2D_CHECK(p_vol.tetrahedra_count() == p.tetrahedra_count());
  C2D_CHECK(p_vol.volumes()[0].material == "steel");

  std::filesystem::remove(step_p);
  std::filesystem::remove(surf_h5m);
  std::filesystem::remove(tet_h5m);
}
