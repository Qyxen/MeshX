// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <filesystem>

#include "meshx/dagmc/dagmc_model.hpp"
#include "meshx/dagmc/h5m_reader.hpp"
#include "meshx/facet/faceting.hpp"
#include "meshx/geom/imprint.hpp"
#include "meshx/geom/model.hpp"
#include "meshx/verify/openmc_verify.hpp"
#include "meshx/verify/verify.hpp"

#include <cstdlib>
#include <fstream>
#include <sys/stat.h>

using namespace meshx;
using namespace meshx::verify;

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

MESHX_TEST("Phase 8: Clean watertight cube-in-cube passes all verification audits") {
  DagmcModel dm = make_clean_cube_in_cube();
  VerifyOptions opts;
  opts.ray_samples = 1000;
  opts.overlap_samples = 500;

  VerifyReport rep = verify_dagmc_model(dm, opts);
  MESHX_CHECK(rep.passed);
  MESHX_CHECK(rep.watertight);
  MESHX_CHECK(rep.total_open_edges == 0);
  MESHX_CHECK(rep.total_ray_leaks == 0);
  MESHX_CHECK(rep.total_faceted_overlaps == 0);
  MESHX_CHECK(rep.issues.empty());

  const std::string text = format_verify_report_text(rep);
  MESHX_CHECK(text.find("PASSED") != std::string::npos);

  const auto jpath =
      std::filesystem::temp_directory_path() / "meshx_verify_test.json";
  MESHX_CHECK(write_verify_report_json(rep, jpath.string()).is_ok());
  MESHX_CHECK(std::filesystem::file_size(jpath) > 50);
  std::filesystem::remove(jpath);
}

MESHX_TEST("Phase 8: Deliberately broken models are detected 100%") {
  // 1. Missing triangle (hole) -> open edges + ray-parity leaks
  {
    DagmcModel dm = make_clean_cube_in_cube();
    dm.mesh.surfaces[0].tris.pop_back();
    VerifyReport rep = verify_dagmc_model(dm, {1000, 0, 42, true, {}, {}});
    MESHX_CHECK(!rep.passed);
    MESHX_CHECK(!rep.watertight);
    MESHX_CHECK(rep.total_open_edges > 0);
    MESHX_CHECK(!rep.open_edge_coords.empty());
    MESHX_CHECK(rep.total_ray_leaks > 0);
  }

  // 2. Inverted volume -> caught by orientation audit
  {
    DagmcModel dm = make_clean_cube_in_cube();
    for (auto& s : dm.mesh.surfaces) {
      for (auto& t : s.tris) std::swap(t[1], t[2]);
    }
    VerifyReport rep = verify_dagmc_model(dm, {0, 0, 42, true, {}, {}});
    MESHX_CHECK(!rep.passed);
    bool found_inv = false;
    for (const auto& iss : rep.issues) {
      if (iss.code == "inverted_volume") found_inv = true;
    }
    MESHX_CHECK(found_inv);
  }

  // 3. Unmerged overlapping cubes -> caught by faceted overlap check
  {
    BRep_Builder b;
    TopoDS_Compound comp;
    b.MakeCompound(comp);
    b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 4, 4, 4).Shape());
    b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(2, 0, 0), 4, 4, 4).Shape());
    geom::Model gm;
    MESHX_REQUIRE(gm.set_shape(comp).is_ok());
    gm.volumes_mut()[0].material = "a";
    gm.volumes_mut()[1].material = "b";
    auto fres = facet_geom_model(gm);
    MESHX_REQUIRE(fres.is_ok());
    DagmcModel dm = make_dagmc_model(std::move(fres.value().model));
    VerifyReport rep = verify_dagmc_model(dm, {200, 500, 42, true, {}, {}});
    MESHX_CHECK(!rep.passed);
    MESHX_CHECK(rep.total_faceted_overlaps > 0);
  }

  // 4. Missing material -> caught by topology audit
  {
    DagmcModel dm = make_clean_cube_in_cube();
    dm.mesh.volumes[0].material.clear();
    VerifyReport rep = verify_dagmc_model(dm, {0, 0, 42, true, {}, {}});
    MESHX_CHECK(!rep.passed);
    bool found_mat = false;
    for (const auto& iss : rep.issues) {
      if (iss.code == "missing_material") found_mat = true;
    }
    MESHX_CHECK(found_mat);
  }
}

MESHX_TEST("OpenMC validator: dummy-material H5M prep, script generation, and subprocess parser") {
  DagmcModel dm = make_clean_cube_in_cube();
  // Strip materials + no graveyard to verify auto_dummy_materials & auto_graveyard.
  dm.mesh.volumes[0].material.clear();
  dm.mesh.volumes[1].material = "void";

  OpenmcVerifyOptions opts;
  opts.particles = 5000;
  opts.volume_samples = 20000;
  const auto tmp = std::filesystem::temp_directory_path();
  const auto test_h5m = tmp / "meshx_openmc_prep.h5m";
  Vec3 lo{}, hi{};
  MESHX_REQUIRE(prepare_openmc_test_h5m(dm, test_h5m.string(), opts, lo, hi).is_ok());

  auto reloaded = read_h5m(test_h5m.string());
  std::filesystem::remove(test_h5m);
  MESHX_REQUIRE(reloaded.is_ok());
  // 2 original volumes (now assigned dummy material) + 1 auto-added graveyard volume
  MESHX_CHECK(reloaded.value().mesh.volumes.size() == 3);
  MESHX_CHECK(reloaded.value().mesh.volumes[0].material == "meshx_dummy");
  MESHX_CHECK(reloaded.value().mesh.volumes[1].material == "meshx_dummy");
  MESHX_CHECK(reloaded.value().mesh.volumes[2].material == "Graveyard");
  bool has_comp_grp = false;
  for (const auto& g : reloaded.value().groups) {
    if (g.name == "mat:meshx_comp_comp") has_comp_grp = true;
  }
  MESHX_CHECK(has_comp_grp);

  const std::string py = build_openmc_validation_script("test_model.h5m", "result.txt", lo, hi, opts);
  MESHX_CHECK(py.find("openmc.DAGMCUniverse") != std::string::npos);
  MESHX_CHECK(py.find("MGXSLibrary") != std::string::npos);
  MESHX_CHECK(py.find("VolumeCalculation") != std::string::npos);

  // Explicit nonexistent interpreter must cleanly report unavailable.
  MESHX_CHECK(find_openmc_python("/nonexistent/openmc_python").empty());

  // Fake executable Python stub simulating passing and lost-particle runs.
  const auto stub_py = tmp / "meshx_fake_openmc_py.sh";
  {
    std::ofstream sf(stub_py);
    sf << "#!/bin/sh\n"
       << "if [ \"$1\" = \"-c\" ]; then exit 0; fi\n"
       << "cat << 'EOF' > result.txt\n"
       << "META|version|0.15.3-test\n"
       << "VOL|meshx_dummy|999.5|1.2\n"
       << "TRANS|5000|0\n"
       << "EOF\n";
  }
  ::chmod(stub_py.c_str(), 0755);
  opts.python_executable = stub_py.string();
  auto rep = verify_with_openmc(dm, opts);
  std::filesystem::remove(stub_py);
  MESHX_REQUIRE(rep.is_ok());
  MESHX_CHECK(rep.value().openmc_available);
  MESHX_CHECK(rep.value().passed);
  MESHX_CHECK(rep.value().particles_simulated == 5000);
  MESHX_CHECK(rep.value().lost_particles == 0);
  MESHX_CHECK(rep.value().volumes.size() == 1);
  MESHX_APPROX(rep.value().volumes[0].volume_cm3, 999.5, 1e-6);
}
