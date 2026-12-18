// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <IGESControl_Writer.hxx>
#include <STEPControl_Writer.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "meshx/facet/facet_import.hpp"
#include "meshx/geom/cad_import.hpp"
#include "meshx/geom/healer.hpp"

using namespace meshx;
using namespace meshx::geom;

namespace {
std::filesystem::path tmp_file(const char* name) {
  return std::filesystem::temp_directory_path() / name;
}
}  // namespace

MESHX_TEST("Phase 3.1 & 3.2: STEP import + magic-byte probing + unit scaling") {
  const auto step_path = tmp_file("meshx_test_box.step");
  const auto wrong_ext = tmp_file("meshx_test_box.dat");
  TopoDS_Shape box = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 20.0, 30.0, 40.0).Shape();

  STEPControl_Writer writer;
  writer.Transfer(box, STEPControl_AsIs);
  MESHX_REQUIRE(writer.Write(step_path.string().c_str()) == IFSelect_RetDone);
  std::filesystem::copy_file(step_path, wrong_ext,
                             std::filesystem::copy_options::overwrite_existing);

  // Magic-byte probe recognizes STEP even with a .dat extension.
  MESHX_CHECK(probe_cad_format(wrong_ext.string()) == CadFormat::Step);

  CadImportOptions opts;
  opts.working_unit = LengthUnit::Centimeter;
  auto res = import_cad(step_path.string(), opts);
  MESHX_REQUIRE(res.is_ok());
  const Model& m = res.value();
  MESHX_REQUIRE(m.volumes().size() == 1);
  // OCCT default STEP unit is mm: 20x30x40 mm -> 2x3x4 cm = 24 cm^3.
  MESHX_APPROX(m.volumes()[0].volume, 24.0, 1e-4);

  std::filesystem::remove(step_path);
  std::filesystem::remove(wrong_ext);
}

MESHX_TEST("Phase 3.3 & 3.4 & 3.8: IGES, BREP file, and in-memory BREP bytes") {
  TopoDS_Shape box = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 10.0, 10.0, 10.0).Shape();

  // IGES round-trip (sews faces into a closed solid)
  const auto iges_path = tmp_file("meshx_test_box.iges");
  IGESControl_Writer iges_w;
  iges_w.AddShape(box);
  iges_w.ComputeModel();
  MESHX_REQUIRE(iges_w.Write(iges_path.string().c_str()));
  MESHX_CHECK(probe_cad_format(iges_path.string()) == CadFormat::Iges);

  CadImportOptions iges_opts;
  iges_opts.override_source_unit = LengthUnit::Centimeter;
  auto iges_res = import_cad(iges_path.string(), iges_opts);
  MESHX_REQUIRE(iges_res.is_ok());
  MESHX_APPROX(iges_res.value().volumes()[0].volume, 1000.0, 1e-3);
  std::filesystem::remove(iges_path);

  // BREP file + in-memory BREP string
  std::ostringstream oss;
  BRepTools::Write(box, oss);
  auto mem_res = import_brep_bytes(oss.str());
  MESHX_REQUIRE(mem_res.is_ok());
  MESHX_APPROX(mem_res.value().volumes()[0].volume, 1000.0, 1e-6);
}

MESHX_TEST("Phase 3.5: Faceted import (OFF + OBJ) welds and orients closed cube") {
  const auto off_path = tmp_file("meshx_cube.off");
  {
    std::ofstream out(off_path);
    out << "OFF\n8 6 0\n"
        << "0 0 0\n1 0 0\n1 1 0\n0 1 0\n"
        << "0 0 1\n1 0 1\n1 1 1\n0 1 1\n"
        << "4 0 3 2 1\n4 4 5 6 7\n4 0 1 5 4\n"
        << "4 2 3 7 6\n4 0 4 7 3\n4 1 2 6 5\n";
  }
  MESHX_CHECK(probe_cad_format(off_path.string()) == CadFormat::Off);
  auto res = import_faceted_file(off_path.string());
  MESHX_REQUIRE(res.is_ok());
  const FacetModel& fm = res.value();
  MESHX_REQUIRE(fm.volumes.size() == 1);
  MESHX_CHECK(count_volume_open_edges(fm, 0) == 0);
  MESHX_APPROX(volume_signed_volume(fm, 0), 1.0, 1e-9);
  std::filesystem::remove(off_path);

  // Also test Gmsh .msh v4.1 import with $PhysicalNames and open-edge extraction.
  const auto msh_path = tmp_file("meshx_cube.msh");
  {
    std::ofstream out(msh_path);
    out << "$MeshFormat\n4.1 0 8\n$EndMeshFormat\n"
        << "$PhysicalNames\n2\n2 1 \"boundary:Reflecting\"\n3 1 \"mat:tungsten\"\n$EndPhysicalNames\n"
        << "$Entities\n0 0 1 1\n1 0 0 0 1 1 1 1 1 0\n1 0 0 0 1 1 1 1 1 1 1\n$EndEntities\n"
        << "$Nodes\n1 8 1 8\n3 1 0 8\n1 2 3 4 5 6 7 8\n"
        << "0 0 0\n1 0 0\n1 1 0\n0 1 0\n0 0 1\n1 0 1\n1 1 1\n0 1 1\n$EndNodes\n"
        << "$Elements\n1 11 1 11\n2 1 2 11\n"
        << "1 1 4 3\n2 1 3 2\n3 5 6 7\n4 5 7 8\n5 1 2 6\n6 1 6 5\n"
        << "7 3 4 8\n8 3 8 7\n9 1 5 8\n10 1 8 4\n11 2 3 7\n$EndElements\n";  // intentionally missing 12th tri -> open edges
  }
  MESHX_CHECK(probe_cad_format(msh_path.string()) == CadFormat::Msh);
  auto msh_res = import_faceted_file(msh_path.string());
  std::filesystem::remove(msh_path);
  MESHX_REQUIRE(msh_res.is_ok());
  MESHX_REQUIRE(msh_res.value().volumes.size() == 1);
  MESHX_CHECK(msh_res.value().volumes[0].material == "tungsten");
  MESHX_CHECK(msh_res.value().surfaces[0].bc == "Reflecting");
  MESHX_CHECK(!collect_open_edge_segments(msh_res.value()).empty());

  // Tet-only v2.2 ASCII .msh (no explicit dim=2 surface triangles) skins watertight surfaces automatically.
  const auto tet2_path = tmp_file("meshx_tet_only_v2.msh");
  {
    std::ofstream out(tet2_path);
    out << "$MeshFormat\n2.2 0 8\n$EndMeshFormat\n"
        << "$PhysicalNames\n1\n3 7 \"Li4SiO4\"\n$EndPhysicalNames\n"
        << "$Nodes\n9\n"
        << "1 0 0 0\n2 1 0 0\n3 1 1 0\n4 0 1 0\n"
        << "5 0 0 1\n6 1 0 1\n7 1 1 1\n8 0 1 1\n9 0.5 0.5 0.5\n$EndNodes\n"
        << "$Elements\n12\n"
        << "1 4 2 7 1  1 3 2 9\n2 4 2 7 1  1 4 3 9\n3 4 2 7 1  5 6 7 9\n4 4 2 7 1  5 7 8 9\n"
        << "5 4 2 7 1  1 2 6 9\n6 4 2 7 1  1 6 5 9\n7 4 2 7 1  3 4 8 9\n8 4 2 7 1  3 8 7 9\n"
        << "9 4 2 7 1  1 5 8 9\n10 4 2 7 1  1 8 4 9\n11 4 2 7 1  2 3 7 9\n12 4 2 7 1  2 7 6 9\n"
        << "$EndElements\n";
  }
  auto tet2_res = import_faceted_file(tet2_path.string());
  std::filesystem::remove(tet2_path);
  MESHX_REQUIRE(tet2_res.is_ok());
  MESHX_REQUIRE(tet2_res.value().volumes.size() == 1);
  MESHX_CHECK(tet2_res.value().volumes[0].material == "Li4SiO4");
  MESHX_CHECK(total_tetrahedra(tet2_res.value()) == 12);
  MESHX_CHECK(count_volume_open_edges(tet2_res.value(), 0) == 0);
  MESHX_APPROX(volume_signed_volume(tet2_res.value(), 0), 1.0, 1e-9);
}

MESHX_TEST("Phase 3.9: Healer fixes inverted solids and removes duplicates") {
  TopoDS_Shape box1 = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2.0, 2.0, 2.0).Shape();
  TopoDS_Shape box_dup = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2.0, 2.0, 2.0).Shape();
  TopoDS_Shape box_inv = BRepPrimAPI_MakeBox(gp_Pnt(5, 0, 0), 2.0, 2.0, 2.0).Shape();
  box_inv.Reverse();

  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, box1);
  b.Add(comp, box_dup);
  b.Add(comp, box_inv);

  Model model;
  MESHX_REQUIRE(model.set_shape(comp).is_ok());
  MESHX_REQUIRE(model.volumes().size() == 3);

  auto hres = heal_model(model);
  MESHX_REQUIRE(hres.is_ok());
  const HealReport& rep = hres.value();
  MESHX_CHECK(rep.duplicates_removed == 1);
  MESHX_CHECK(rep.inverted_fixed == 1);
  MESHX_CHECK(model.volumes().size() == 2);
}

MESHX_TEST("Phase 3 robustness: missing or corrupt files return clean Error") {
  MESHX_CHECK(import_cad("/nonexistent/file.step").is_err());
  MESHX_CHECK(import_brep_bytes("not valid brep data").is_err());

  // 1. Empty 84-byte binary STL (0 triangles) reports a clear 0-triangle error.
  const auto empty_stl = tmp_file("meshx_empty_0tri.stl");
  {
    std::ofstream out(empty_stl, std::ios::binary);
    char hdr[84]{};
    std::memcpy(hdr, "MESH", 4);
    out.write(hdr, sizeof(hdr));
  }
  auto eres = import_faceted_file(empty_stl.string());
  MESHX_CHECK((eres.is_err() && eres.error().message.find("0 triangles") != std::string::npos));
  std::filesystem::remove(empty_stl);

  // 2. Binary STL with trailing padding bytes and uppercase ASCII STL both parse.
  const auto pad_stl = tmp_file("meshx_padded_bin.stl");
  {
    std::ofstream out(pad_stl, std::ios::binary);
    char hdr[84]{};
    const std::uint32_t n = 1;
    std::memcpy(hdr + 80, &n, 4);
    out.write(hdr, sizeof(hdr));
    const float rec[12] = {0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0};
    out.write(reinterpret_cast<const char*>(rec), sizeof(rec));
    const std::uint16_t attr = 0;
    out.write(reinterpret_cast<const char*>(&attr), 2);
    out.write("PAD!", 4);
  }
  auto pres = import_faceted_file(pad_stl.string());
  MESHX_CHECK((pres.is_ok() && pres.value().surfaces[0].tris.size() == 1));
  std::filesystem::remove(pad_stl);

  const auto asc_stl = tmp_file("meshx_upper_ascii.stl");
  {
    std::ofstream out(asc_stl);
    out << "SOLID TEST\nFACET NORMAL 0 0 1\nOUTER LOOP\n"
        << "VERTEX 0 0 0\nVERTEX 1 0 0\nVERTEX 0 1 0\n"
        << "ENDLOOP\nENDFACET\nENDSOLID TEST\n";
  }
  auto ares = import_faceted_file(asc_stl.string());
  MESHX_CHECK((ares.is_ok() && ares.value().surfaces[0].tris.size() == 1));
  std::filesystem::remove(asc_stl);
}
