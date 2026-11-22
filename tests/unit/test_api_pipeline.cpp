// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <STEPControl_Writer.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "meshx/api/project.hpp"
#include "meshx/api/python_cad.hpp"

using namespace meshx::api;

MESHX_TEST("Phase 9.1 & 9.2: End-to-end Project facade and Recipe pipeline") {
  const auto tmp = std::filesystem::temp_directory_path();
  const auto step_path = tmp / "meshx_p9_two_blocks.step";
  const auto h5m_path = tmp / "meshx_p9_out.h5m";
  const auto vtk_path = tmp / "meshx_p9_out.vtk";
  const auto rep_path = tmp / "meshx_p9_report.json";
  const auto recipe_path = tmp / "meshx_p9_recipe.yaml";

  // Write a two-block touching STEP file (in mm: 20x20x20 mm = 2x2x2 cm each).
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 20, 20, 20).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(20, 0, 0), 20, 20, 20).Shape());
  STEPControl_Writer w;
  w.Transfer(comp, STEPControl_AsIs);
  MESHX_REQUIRE(w.Write(step_path.string().c_str()) == IFSelect_RetDone);

  // 1. Project facade end-to-end
  Project p;
  MESHX_REQUIRE(p.import_cad(step_path.string()).is_ok());
  MESHX_REQUIRE(p.volumes().size() == 2);
  MESHX_REQUIRE(p.heal().is_ok());
  MESHX_REQUIRE(p.imprint().is_ok());
  MESHX_CHECK(p.assign_material({1}, "fuel") == 1);
  MESHX_CHECK(p.assign_material({2}, "shield") == 1);
  MESHX_CHECK(p.unassigned_volumes().empty());
  p.enable_graveyard(0.20, 0.0, 2.0);
  MESHX_REQUIRE(p.facet(0.05, 15.0).is_ok());
  MESHX_CHECK(!p.mesh_buffer().triangles.empty());

  auto vres = p.verify(500, 200, true);
  MESHX_REQUIRE(vres.is_ok());
  MESHX_CHECK(vres.value().passed);
  MESHX_CHECK(vres.value().watertight);
  MESHX_CHECK(vres.value().total_volumes == 3);  // 2 blocks + graveyard

  MESHX_REQUIRE(p.export_dagmc(h5m_path.string(), vtk_path.string(), rep_path.string()).is_ok());
  MESHX_CHECK(std::filesystem::exists(h5m_path));
  MESHX_CHECK(std::filesystem::exists(vtk_path));
  MESHX_CHECK(std::filesystem::exists(rep_path));

  // Verify exported .h5m standalone
  auto hv = verify_h5m_file(h5m_path.string(), 500);
  MESHX_REQUIRE(hv.is_ok());
  MESHX_CHECK(hv.value().passed);
  MESHX_CHECK(hv.value().watertight);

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
  MESHX_REQUIRE(r_loaded.is_ok());
  auto r_run = run_recipe(r_loaded.value());
  MESHX_REQUIRE(r_run.is_ok());
  MESHX_CHECK(r_run.value().watertight);

  std::filesystem::remove(step_path);
  std::filesystem::remove(h5m_path);
  std::filesystem::remove(vtk_path);
  std::filesystem::remove(rep_path);
  std::filesystem::remove(recipe_path);
}

MESHX_TEST("Volumetric Tet4 .h5m export via Project facade and reload") {
  if (!is_gmsh_backend_available()) return;
  const auto tmp = std::filesystem::temp_directory_path();
  const auto step_p = tmp / "meshx_tet_h5m_src.step";
  const auto surf_h5m = tmp / "meshx_tet_h5m_surf.h5m";
  const auto tet_h5m = tmp / "meshx_tet_h5m_vol.h5m";

  STEPControl_Writer w;
  w.Transfer(BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 20, 20, 20).Shape(), STEPControl_AsIs);
  MESHX_REQUIRE(w.Write(step_p.string().c_str()) == IFSelect_RetDone);

  Project p;
  MESHX_REQUIRE(p.import_cad(step_p.string()).is_ok());
  MESHX_CHECK(p.assign_material({1}, "steel") == 1);
  MESHX_REQUIRE(p.facet(0.0, 15.0, {}, {}, 0.8, 1.2, "gmsh", true, 5, 10).is_ok());
  MESHX_REQUIRE(p.tetrahedra_count() > 0);
  MESHX_REQUIRE(p.export_dagmc(surf_h5m.string(), "", "", "", tet_h5m.string()).is_ok());

  Project p_surf, p_vol;
  MESHX_REQUIRE(p_surf.import_cad(surf_h5m.string()).is_ok());
  MESHX_CHECK(p_surf.tetrahedra_count() == 0);
  MESHX_REQUIRE(p_vol.import_cad(tet_h5m.string()).is_ok());
  MESHX_CHECK(p_vol.tetrahedra_count() == p.tetrahedra_count());
  MESHX_CHECK(p_vol.volumes()[0].material == "steel");

  std::filesystem::remove(step_p);
  std::filesystem::remove(surf_h5m);
  std::filesystem::remove(tet_h5m);
}

MESHX_TEST("Python CAD script import (Paramak/CadQuery bridge, units, materials, colors)") {
  namespace fs = std::filesystem;
  const fs::path work = fs::temp_directory_path() / "meshx_pycad_unit_test";
  fs::remove_all(work);
  fs::create_directories(work / "OCP");

  // Generate genuine OCCT ASCII BREP for two touching 10x10x10 solids.
  TopoDS_Shape s1 = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 10, 10, 10).Shape();
  TopoDS_Shape s2 = BRepPrimAPI_MakeBox(gp_Pnt(10, 0, 0), 10, 10, 10).Shape();
  auto to_brep = [](const TopoDS_Shape& sh) {
    std::ostringstream oss;
    BRepTools::Write(sh, oss);
    return oss.str();
  };
  {
    std::ofstream b1(work / "s1.brep"); b1 << to_brep(s1);
    std::ofstream b2(work / "s2.brep"); b2 << to_brep(s2);
  }
  // Minimal fake OCP + cadquery + paramak stack in `work` (picked up via sys.path[0]).
  {
    std::ofstream ocp_init(work / "OCP" / "__init__.py"); ocp_init << "";
    std::ofstream ocp_bt(work / "OCP" / "BRepTools.py");
    ocp_bt << "from pathlib import Path\nclass BRepTools:\n    @staticmethod\n"
              "    def Write_s(comp, path):\n"
              "        # Single-compound test fixture: pick 10x10x10+10x10x10 compound saved alongside\n"
              "        Path(path).write_bytes((Path(__file__).resolve().parents[1] / 'comp.brep').read_bytes())\n"
              "        return True\n";
    std::ofstream ocp_b(work / "OCP" / "BRep.py");
    ocp_b << "class BRep_Builder:\n    def MakeCompound(self, c): pass\n    def Add(self, c, s): pass\n";
    std::ofstream ocp_t(work / "OCP" / "TopoDS.py");
    ocp_t << "class TopoDS_Compound: pass\n";

    BRep_Builder b; TopoDS_Compound comp; b.MakeCompound(comp); b.Add(comp, s1); b.Add(comp, s2);
    std::ofstream cb(work / "comp.brep"); cb << to_brep(comp);

    std::ofstream cq_py(work / "cadquery.py");
    cq_py << "class Shape:\n    def __init__(self, idx): self.wrapped = idx\n"
             "    def Solids(self): return [self]\n";
    std::ofstream pm_py(work / "paramak.py");
    pm_py << "import cadquery\n"
             "class _Comp:\n"
             "    def __init__(self, name, material_tag, color, idx):\n"
             "        self.name = name; self.material_tag = material_tag\n"
             "        self.color = color; self.solid = cadquery.Shape(idx)\n"
             "class BallReactor:\n"
             "    def __init__(self):\n"
             "        self.shapes_and_components = [\n"
             "            _Comp('plasma', 'vacuum', (0.9, 0.2, 0.8), 1),\n"
             "            _Comp('blanket', 'Li4SiO4', (0.2, 0.6, 0.3), 2),\n"
             "        ]\n"
             "    @property\n    def solid(self): return self.shapes_and_components\n";
    std::ofstream script(work / "reactor.py");
    script << "import paramak\nmy_tokamak = paramak.BallReactor()\nprint('built tokamak')\n";
  }

  Project p;
  std::string log;
  // Pass /usr/bin/python3 (or env python3) with source_unit="mm" -> 10mm cube = 1 cm^3!
  const char* py_exe = "/usr/bin/python3";
  MESHX_REQUIRE(p.import_python_script((work / "reactor.py").string(), py_exe, "", "mm", {}, {}, &log).is_ok());
  MESHX_CHECK(log.find("built tokamak") != std::string::npos);
  MESHX_REQUIRE(p.volumes().size() == 2);
  MESHX_CHECK(p.volumes()[0].name == "plasma");
  MESHX_CHECK(p.volumes()[0].material == "vacuum");
  MESHX_CHECK(p.volumes()[1].name == "blanket");
  MESHX_CHECK(p.volumes()[1].material == "Li4SiO4");
  MESHX_CHECK(std::abs(p.volumes()[0].volume - 1.0) < 1e-4);
  MESHX_CHECK(p.volumes()[0].color.r > 0.8f);

  MESHX_REQUIRE(p.imprint().is_ok());
  MESHX_REQUIRE(p.facet(0.02, 15.0).is_ok());
  auto v = p.verify(400, 100, true);
  MESHX_REQUIRE(v.is_ok());
  MESHX_CHECK(v.value().passed);
  MESHX_CHECK(v.value().watertight);

  fs::remove_all(work);
}
