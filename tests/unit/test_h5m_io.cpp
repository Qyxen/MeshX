// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <filesystem>

#include "cad2dagmc/dagmc/companion_io.hpp"
#include "cad2dagmc/dagmc/dagmc_model.hpp"
#include "cad2dagmc/dagmc/h5m_reader.hpp"
#include "cad2dagmc/dagmc/h5m_writer.hpp"
#include "cad2dagmc/facet/facet_import.hpp"
#include "cad2dagmc/facet/faceting.hpp"
#include "cad2dagmc/geom/imprint.hpp"
#include "cad2dagmc/geom/model.hpp"

using namespace cad2dagmc;

C2D_TEST("Phase 7.4, 7.5, 7.6 & 7.7: H5M round-trip, retag, VTK, and binary STL") {
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2, 2, 2).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(2, 0, 0), 2, 2, 2).Shape());

  geom::Model gm;
  C2D_REQUIRE(gm.set_shape(comp).is_ok());
  gm.volumes_mut()[0].material = "fuel";
  gm.volumes_mut()[1].material = "shield";
  C2D_REQUIRE(geom::imprint_and_merge(gm).is_ok());

  auto fres = facet_geom_model(gm);
  C2D_REQUIRE(fres.is_ok());
  FacetModel fm = std::move(fres.value().model);
  fm.surfaces[0].bc = "Reflecting";
  DagmcModel dm = make_dagmc_model(std::move(fm), {"0.1.0", "cm", "mm", 0.1});

  const auto tmp = std::filesystem::temp_directory_path();
  const auto h5m_v1 = tmp / "cad2dagmc_p7_v1.h5m";
  const auto h5m_v2 = tmp / "cad2dagmc_p7_v2.h5m";
  const auto vtk_p = tmp / "cad2dagmc_p7.vtk";
  const auto stl_p = tmp / "cad2dagmc_p7_vol0.stl";

  // 1. Write -> read round-trip equality
  C2D_REQUIRE(write_h5m(dm, h5m_v1.string()).is_ok());
  auto loaded = read_h5m(h5m_v1.string());
  C2D_REQUIRE(loaded.is_ok());
  const DagmcModel& dm2 = loaded.value();
  C2D_CHECK(dm2.mesh.nodes.size() == dm.mesh.nodes.size());
  C2D_CHECK(dm2.mesh.surfaces.size() == dm.mesh.surfaces.size());
  C2D_CHECK(dm2.mesh.volumes.size() == 2);
  C2D_CHECK(dm2.mesh.volumes[0].material == "fuel");
  C2D_CHECK(dm2.mesh.volumes[1].material == "shield");
  C2D_CHECK(dm2.mesh.surfaces[0].bc == "Reflecting");
  C2D_CHECK(dm2.provenance.source_unit == "mm");
  C2D_APPROX(dm2.provenance.unit_scale, 0.1, 1e-12);
  C2D_CHECK(count_volume_open_edges(dm2.mesh, 0) == 0);
  C2D_CHECK(count_volume_open_edges(dm2.mesh, 1) == 0);

  // 2. Retag without refaceting
  RetagOptions ropts;
  ropts.rename_materials["fuel"] = "MOX";
  ropts.volume_materials[2] = "EUROFER97";
  C2D_REQUIRE(retag_h5m(h5m_v1.string(), h5m_v2.string(), ropts).is_ok());
  auto retagged = read_h5m(h5m_v2.string());
  C2D_REQUIRE(retagged.is_ok());
  C2D_CHECK(retagged.value().mesh.volumes[0].material == "MOX");
  C2D_CHECK(retagged.value().mesh.volumes[1].material == "EUROFER97");
  C2D_CHECK(retagged.value().mesh.nodes.size() == dm.mesh.nodes.size());

  // 3. Companion VTK + binary STL round-trip
  C2D_REQUIRE(write_vtk(dm, vtk_p.string()).is_ok());
  C2D_CHECK(std::filesystem::file_size(vtk_p) > 100);
  C2D_REQUIRE(write_volume_stl(dm.mesh, 0, stl_p.string()).is_ok());
  auto stl_back = import_faceted_file(stl_p.string());
  C2D_REQUIRE(stl_back.is_ok());
  C2D_APPROX(volume_signed_volume(stl_back.value(), 0), 8.0, 1e-5);

  std::filesystem::remove(h5m_v1);
  std::filesystem::remove(h5m_v2);
  std::filesystem::remove(vtk_p);
  std::filesystem::remove(stl_p);
}
