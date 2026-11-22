// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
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

C2D_TEST("H5M import -> discrete Gmsh remesh (Tri3 + Tet4) -> export -> Tet4 readback") {
  if (!is_gmsh_backend_available()) return;

  const auto tmp = std::filesystem::temp_directory_path();
  const auto step_path = tmp / "cad2dagmc_h5m_remesh_src.step";
  const auto h5m_in = tmp / "cad2dagmc_h5m_remesh_in.h5m";
  const auto h5m_out = tmp / "cad2dagmc_h5m_remesh_out.h5m";
  const auto msh_out = tmp / "cad2dagmc_h5m_remesh_out.msh";

  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 20, 20, 20).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(20, 0, 0), 20, 20, 20).Shape());
  STEPControl_Writer w;
  w.Transfer(comp, STEPControl_AsIs);
  C2D_REQUIRE(w.Write(step_path.string().c_str()) == IFSelect_RetDone);

  {
    Project src;
    C2D_REQUIRE(src.import_cad(step_path.string()).is_ok());
    C2D_REQUIRE(src.imprint().is_ok());
    C2D_CHECK(src.assign_material({1}, "fuel") == 1);
    C2D_CHECK(src.assign_material({2}, "shield") == 1);
    C2D_CHECK(src.set_surface_bc({1}, "vacuum") == 1);
    C2D_REQUIRE(src.facet(0.05, 15.0).is_ok());
    C2D_REQUIRE(src.export_dagmc(h5m_in.string()).is_ok());
  }

  Project p2;
  C2D_REQUIRE(p2.import_cad(h5m_in.string()).is_ok());
  C2D_CHECK(!p2.has_geometry());
  C2D_CHECK(p2.has_facets());
  C2D_CHECK(p2.tetrahedra_count() == 0);
  C2D_REQUIRE(p2.volumes().size() == 2);

  C2D_REQUIRE(p2.facet(0.0, 15.0, {}, {}, 0.8, 1.2, "gmsh", true, 6, 1).is_ok());
  C2D_CHECK(!p2.mesh_buffer().triangles.empty());
  C2D_CHECK(p2.tetrahedra_count() > 0);
  C2D_REQUIRE(p2.volumes().size() == 2);
  C2D_CHECK(p2.volumes()[0].material == "fuel");
  C2D_CHECK(p2.volumes()[1].material == "shield");
  const auto surfs2 = p2.surfaces();
  bool found_vac = false;
  for (const auto& s : surfs2) found_vac = found_vac || (s.bc == "vacuum");
  C2D_CHECK(found_vac);

  auto vr = p2.verify(500, 200, true);
  C2D_REQUIRE(vr.is_ok());
  C2D_CHECK(vr.value().watertight);
  C2D_REQUIRE(p2.export_dagmc(h5m_out.string(), "", "", msh_out.string()).is_ok());
  C2D_CHECK(std::filesystem::exists(msh_out));

  auto hv2 = verify_h5m_file(h5m_out.string(), 500);
  C2D_REQUIRE(hv2.is_ok());
  C2D_CHECK(hv2.value().watertight);
  C2D_CHECK(hv2.value().total_triangles > 20);

  // Verify re-importing remeshed .h5m and 2D-only surface remesh path
  Project p3;
  C2D_REQUIRE(p3.import_cad(h5m_out.string()).is_ok());
  C2D_CHECK(p3.has_facets());
  C2D_CHECK(!p3.mesh_buffer().triangles.empty());
  C2D_REQUIRE(p3.facet(0.0, 15.0, {}, {}, 1.0, 1.5, "gmsh", false, 5, 10).is_ok());
  C2D_CHECK(!p3.mesh_buffer().triangles.empty());
  C2D_CHECK(p3.tetrahedra_count() == 0);
  C2D_CHECK(p3.verify(500, 200, true).value().watertight);

  std::filesystem::remove(step_path);
  std::filesystem::remove(h5m_in);
  std::filesystem::remove(h5m_out);
  std::filesystem::remove(msh_out);
}

C2D_TEST("H5M multi-component curved (cylinder + torus) parallel discrete Gmsh remesh") {
  if (!is_gmsh_backend_available()) return;

  const auto tmp = std::filesystem::temp_directory_path();
  const auto step_path = tmp / "cad2dagmc_curved_remesh.step";
  const auto h5m_in = tmp / "cad2dagmc_curved_remesh_in.h5m";

  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 15.0, 30.0).Shape());
  b.Add(comp, BRepPrimAPI_MakeTorus(gp_Ax2(gp_Pnt(80, 0, 0), gp_Dir(0, 0, 1)), 20.0, 6.0).Shape());
  STEPControl_Writer w;
  w.Transfer(comp, STEPControl_AsIs);
  C2D_REQUIRE(w.Write(step_path.string().c_str()) == IFSelect_RetDone);

  {
    Project src;
    C2D_REQUIRE(src.import_cad(step_path.string()).is_ok());
    C2D_CHECK(src.assign_material({1}, "steel") == 1);
    C2D_CHECK(src.assign_material({2}, "copper") == 1);
    C2D_REQUIRE(src.facet(0.05, 10.0).is_ok());
    C2D_REQUIRE(src.export_dagmc(h5m_in.string()).is_ok());
  }

  Project p;
  C2D_REQUIRE(p.import_cad(h5m_in.string()).is_ok());
  C2D_REQUIRE(p.volumes().size() == 2);
  C2D_REQUIRE(p.facet(0.0, 15.0, {}, {}, 0.15, 0.30, "gmsh", false, 5, 10).is_ok());
  C2D_CHECK(p.volumes()[0].material == "steel");
  C2D_CHECK(p.volumes()[1].material == "copper");
  auto vr = p.verify(500, 200, true);
  C2D_REQUIRE(vr.is_ok());
  C2D_CHECK(vr.value().watertight);
  C2D_CHECK(vr.value().total_open_edges == 0);

  std::filesystem::remove(step_path);
  std::filesystem::remove(h5m_in);
}
