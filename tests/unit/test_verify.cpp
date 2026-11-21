// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <filesystem>

#include "cad2dagmc/dagmc/dagmc_model.hpp"
#include "cad2dagmc/facet/faceting.hpp"
#include "cad2dagmc/geom/imprint.hpp"
#include "cad2dagmc/geom/model.hpp"
#include "cad2dagmc/verify/verify.hpp"

using namespace cad2dagmc;
using namespace cad2dagmc::verify;

namespace {
DagmcModel make_clean_cube_in_cube() {
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(-5, -5, -5), 10, 10, 10).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(-2, -2, -2), 4, 4, 4).Shape());

  geom::Model gm;
  (void)gm.set_shape(comp);
  gm.volumes_mut()[0].material = "shield";
  gm.volumes_mut()[1].material = "fuel";
  geom::ImprintOptions iopts;
  iopts.overlaps = geom::OverlapPolicy::Ignore;
  (void)geom::imprint_and_merge(gm, iopts);
  auto fres = facet_geom_model(gm);
  return make_dagmc_model(std::move(fres.value().model));
}
}  // namespace

C2D_TEST("Phase 8: Clean watertight cube-in-cube passes all verification audits") {
  DagmcModel dm = make_clean_cube_in_cube();
  VerifyOptions opts;
  opts.ray_samples = 1000;
  opts.overlap_samples = 500;

  VerifyReport rep = verify_dagmc_model(dm, opts);
  C2D_CHECK(rep.passed);
  C2D_CHECK(rep.watertight);
  C2D_CHECK(rep.total_open_edges == 0);
  C2D_CHECK(rep.total_ray_leaks == 0);
  C2D_CHECK(rep.total_faceted_overlaps == 0);
  C2D_CHECK(rep.issues.empty());

  const std::string text = format_verify_report_text(rep);
  C2D_CHECK(text.find("PASSED") != std::string::npos);

  const auto jpath =
      std::filesystem::temp_directory_path() / "cad2dagmc_verify_test.json";
  C2D_CHECK(write_verify_report_json(rep, jpath.string()).is_ok());
  C2D_CHECK(std::filesystem::file_size(jpath) > 50);
  std::filesystem::remove(jpath);
}

C2D_TEST("Phase 8: Deliberately broken models are detected 100%") {
  // 1. Missing triangle (hole) -> open edges + ray-parity leaks
  {
    DagmcModel dm = make_clean_cube_in_cube();
    dm.mesh.surfaces[0].tris.pop_back();
    VerifyReport rep = verify_dagmc_model(dm, {1000, 0, 42, true, {}, {}});
    C2D_CHECK(!rep.passed);
    C2D_CHECK(!rep.watertight);
    C2D_CHECK(rep.total_open_edges > 0);
    C2D_CHECK(!rep.open_edge_coords.empty());
    C2D_CHECK(rep.total_ray_leaks > 0);
  }

  // 2. Inverted volume -> caught by orientation audit
  {
    DagmcModel dm = make_clean_cube_in_cube();
    for (auto& s : dm.mesh.surfaces) {
      for (auto& t : s.tris) std::swap(t[1], t[2]);
    }
    VerifyReport rep = verify_dagmc_model(dm, {0, 0, 42, true, {}, {}});
    C2D_CHECK(!rep.passed);
    bool found_inv = false;
    for (const auto& iss : rep.issues) {
      if (iss.code == "inverted_volume") found_inv = true;
    }
    C2D_CHECK(found_inv);
  }

  // 3. Unmerged overlapping cubes -> caught by faceted overlap check
  {
    BRep_Builder b;
    TopoDS_Compound comp;
    b.MakeCompound(comp);
    b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 4, 4, 4).Shape());
    b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(2, 0, 0), 4, 4, 4).Shape());
    geom::Model gm;
    C2D_REQUIRE(gm.set_shape(comp).is_ok());
    gm.volumes_mut()[0].material = "a";
    gm.volumes_mut()[1].material = "b";
    auto fres = facet_geom_model(gm);
    C2D_REQUIRE(fres.is_ok());
    DagmcModel dm = make_dagmc_model(std::move(fres.value().model));
    VerifyReport rep = verify_dagmc_model(dm, {200, 500, 42, true, {}, {}});
    C2D_CHECK(!rep.passed);
    C2D_CHECK(rep.total_faceted_overlaps > 0);
  }

  // 4. Missing material -> caught by topology audit
  {
    DagmcModel dm = make_clean_cube_in_cube();
    dm.mesh.volumes[0].material.clear();
    VerifyReport rep = verify_dagmc_model(dm, {0, 0, 42, true, {}, {}});
    C2D_CHECK(!rep.passed);
    bool found_mat = false;
    for (const auto& iss : rep.issues) {
      if (iss.code == "missing_material") found_mat = true;
    }
    C2D_CHECK(found_mat);
  }
}
