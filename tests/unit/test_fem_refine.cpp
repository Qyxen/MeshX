// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <gp_Ax2.hxx>
#include <gp_Pnt.hxx>

#include <filesystem>

#include "meshx/api/project.hpp"
#include "meshx/dagmc/exodus_io.hpp"
#include "meshx/facet/faceting.hpp"
#include "meshx/facet/gmsh_facet.hpp"
#include "meshx/geom/model.hpp"
#include "meshx/geom/persistence.hpp"
#include "meshx/verify/fem_verify.hpp"

using namespace meshx;

MESHX_TEST("Phase F6: Skewed sliver tet triggers aspect-ratio, dihedral, and marker diagnostics") {
  FacetModel m;
  m.nodes = {
      {0.0, 0.0, 0.0},
      {1.0, 0.0, 0.0},
      {0.5, 0.01, 0.0},
      {0.5, 0.005, 0.0005},
  };
  FacetVolume v{1, "sliver", "steel", {}, {{0, 1, 2, 3}}, 1, {}};
  m.volumes.push_back(std::move(v));
  skin_tet_volumes_to_surfaces(m);

  verify::FemVerifyOptions opts;
  opts.min_scaled_jacobian = 0.10;
  opts.max_aspect_ratio = 20.0;
  opts.min_dihedral_deg = 10.0;
  const verify::FemVerifyReport rep = verify::verify_fem_mesh(m, nullptr, opts);

  MESHX_CHECK(rep.conformal_boundary);
  MESHX_CHECK(rep.inverted_tets == 0);
  MESHX_CHECK(rep.poor_tets == 1);
  MESHX_CHECK(rep.max_aspect_ratio > 20.0);
  MESHX_CHECK(rep.min_dihedral_deg < 10.0);
  MESHX_REQUIRE(rep.markers.size() == 1);
  MESHX_APPROX(rep.markers[0].centroid.x, 0.5, 1e-6);
}

MESHX_TEST("Phase F6: Curved cylinder mesh convergence and thin-wall auto_refine_fem") {
  if (!is_gmsh_available()) return;

  // 1. Cylinder volume error decreases with mesh refinement and TET10 runs cleanly
  {
    TopoDS_Shape cyl = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 4.0, 10.0).Shape();
    geom::Model gm;
    MESHX_REQUIRE(gm.set_shape(cyl).is_ok());
    gm.volumes_mut()[0].name = "vessel";
    gm.volumes_mut()[0].material = "inconel";

    FacetingSpec coarse_spec;
    coarse_spec.backend = MesherBackend::Gmsh;
    coarse_spec.generate_volume_tets = true;
    coarse_spec.max_mesh_size = 5.0;
    auto r_coarse = facet_geom_model(gm, coarse_spec);
    MESHX_REQUIRE(r_coarse.is_ok());
    const auto q_coarse = verify::verify_fem_mesh(r_coarse.value().model, &gm);

    FacetingSpec fine_spec = coarse_spec;
    fine_spec.max_mesh_size = 1.5;
    fine_spec.element_order = 2;
    auto r_fine = facet_geom_model(gm, fine_spec);
    MESHX_REQUIRE(r_fine.is_ok());
    FacetModel fine_mesh = std::move(r_fine.value().model);
    sync_fem_sets_from_mesh(fine_mesh);
    const auto q_fine = verify::verify_fem_mesh(fine_mesh, &gm);

    MESHX_CHECK(q_fine.passed);
    MESHX_CHECK(q_fine.conformal_boundary);
    MESHX_CHECK(q_fine.elem_order == 2);
    MESHX_CHECK(q_fine.total_tet10 > 20);
    MESHX_CHECK(q_fine.max_rel_volume_error <= q_coarse.max_rel_volume_error + 1e-6);
    MESHX_CHECK(q_fine.max_rel_volume_error < 0.02);
  }

  // 2. Curved thin-wall hollow pipe converges via Project::auto_refine_fem + Exodus round-trip
  {
    TopoDS_Shape outer = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 5.0, 8.0).Shape();
    TopoDS_Shape inner = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 4.4, 8.0).Shape();
    TopoDS_Shape pipe = BRepAlgoAPI_Cut(outer, inner).Shape();

    const auto tmp = std::filesystem::temp_directory_path() / "meshx_f6_refine";
    std::filesystem::create_directories(tmp);
    const auto exo_p = tmp / "pipe_refined.exo";
    const auto vtu_p = tmp / "pipe_refined.vtu";
    const auto rec_p = tmp / "pipe_recipe.yaml";
    const auto brep_p = tmp / "pipe.brep";
    {
      geom::Model gm;
      MESHX_REQUIRE(gm.set_shape(pipe).is_ok());
      gm.volumes_mut()[0].name = "cladding_tube";
      gm.volumes_mut()[0].material = "zircaloy";
      MESHX_REQUIRE(geom::save_model_project(gm, (tmp / "proj_tmp").string()).is_ok());
      std::filesystem::copy_file(tmp / "proj_tmp" / "geometry.brep", brep_p,
                                 std::filesystem::copy_options::overwrite_existing);
    }

    api::Recipe rec;
    rec.workbench = "fem";
    rec.input_file = brep_p.string();
    rec.mesher = "gmsh";
    rec.max_mesh_size = 3.5;
    rec.auto_refine = true;
    rec.refine_iters = 3;
    rec.min_jacobian = 0.15;
    rec.output_exo = exo_p.string();
    rec.output_vtu = vtu_p.string();
    MESHX_REQUIRE(api::save_recipe_file(rec, rec_p.string()).is_ok());

    auto loaded = api::load_recipe_file(rec_p.string());
    MESHX_REQUIRE(loaded.is_ok());
    auto res = api::run_recipe(loaded.value());
    MESHX_REQUIRE(res.is_ok());
    MESHX_CHECK(res.value().passed);
    MESHX_CHECK(res.value().watertight);
    MESHX_CHECK(res.value().total_triangles > 50);
    MESHX_REQUIRE(std::filesystem::exists(exo_p));
    MESHX_REQUIRE(std::filesystem::exists(vtu_p));

    auto back = read_exodus(exo_p.string());
    MESHX_REQUIRE(back.is_ok());
    MESHX_CHECK(back.value().volumes.size() == 1);
    MESHX_CHECK(verify::verify_fem_mesh(back.value()).passed);

    std::filesystem::remove_all(tmp);
  }
}
