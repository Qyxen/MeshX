// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <gp_Pnt.hxx>

#include <cmath>

#include "cad2dagmc/facet/faceting.hpp"
#include "cad2dagmc/geom/model.hpp"

using namespace cad2dagmc;

C2D_TEST("Phase 6.1 & 6.6: Sphere volume converges from Coarse to Fine preset") {
  geom::Model m;
  C2D_REQUIRE(m.set_shape(BRepPrimAPI_MakeSphere(gp_Pnt(0, 0, 0), 5.0).Shape()).is_ok());
  m.volumes_mut()[0].name = "core_sphere";
  m.volumes_mut()[0].material = "UO2";

  const FacetingSpec coarse = make_faceting_spec(FacetPreset::Coarse, m.bbox().diagonal());
  const FacetingSpec fine = make_faceting_spec(FacetPreset::Fine, m.bbox().diagonal());

  auto r_coarse = facet_geom_model(m, coarse);
  auto r_fine = facet_geom_model(m, fine);
  C2D_REQUIRE(r_coarse.is_ok() && r_fine.is_ok());

  C2D_CHECK(count_volume_open_edges(r_coarse.value().model, 0) == 0);
  C2D_CHECK(count_volume_open_edges(r_fine.value().model, 0) == 0);
  C2D_CHECK(r_fine.value().quality.total_triangles > r_coarse.value().quality.total_triangles);
  C2D_CHECK(r_fine.value().accuracy.max_rel_volume_error <
            r_coarse.value().accuracy.max_rel_volume_error);
  C2D_CHECK(r_fine.value().accuracy.max_rel_volume_error < 5e-3);
  C2D_CHECK(r_fine.value().model.volumes[0].name == "core_sphere");
  C2D_CHECK(r_fine.value().model.volumes[0].material == "UO2");
}

C2D_TEST("Phase 6.2 & 6.10: Cone and thin plate are zero-weld watertight") {
  // Cone (has pole / degenerate edge)
  {
    geom::Model m;
    C2D_REQUIRE(m.set_shape(BRepPrimAPI_MakeCone(3.0, 0.0, 6.0).Shape()).is_ok());
    auto res = facet_geom_model(m, make_faceting_spec(FacetPreset::Medium, m.bbox().diagonal()));
    C2D_REQUIRE(res.is_ok());
    C2D_CHECK(res.value().edge_mismatches == 0);
    C2D_CHECK(count_volume_open_edges(res.value().model, 0) == 0);
    C2D_CHECK(res.value().accuracy.max_rel_volume_error < 1e-2);
  }
  // Thin plate (100 x 100 x 0.05)
  {
    geom::Model m;
    C2D_REQUIRE(m.set_shape(BRepPrimAPI_MakeBox(100.0, 100.0, 0.05).Shape()).is_ok());
    auto res = facet_geom_model(m);
    C2D_REQUIRE(res.is_ok());
    C2D_CHECK(count_volume_open_edges(res.value().model, 0) == 0);
    C2D_CHECK(res.value().accuracy.max_rel_volume_error < 1e-6);
  }
}

C2D_TEST("Phase 6.3 & 6.4: T-junction sealing and inverted-volume orientation fix") {
  // Build a unit cube where one face is split at midpoint (0.5, 0, 0) creating a T-junction.
  FacetModel fm;
  fm.nodes = {
      {0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0},
      {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1},
      {0.5, 0, 0},  // node 8: midpoint on edge (0, 1)
  };
  FacetSurface s;
  s.global_id = 1;
  s.fwd_vol = 0;
  // Front face (y=0) uses midpoint node 8; bottom face (z=0) still uses edge (0, 1)!
  s.tris = {
      {0, 2, 1}, {0, 3, 2},        // bottom (has edge 1->0)
      {4, 5, 6}, {4, 6, 7},        // top
      {0, 8, 5}, {8, 1, 5}, {0, 5, 4},  // front (split at node 8!)
      {2, 3, 7}, {2, 7, 6},        // back
      {0, 4, 7}, {0, 7, 3},        // left
      {1, 2, 6}, {1, 6, 5},        // right
  };
  // Invert all triangles to also test orient_volumes_outward!
  for (auto& t : s.tris) std::swap(t[1], t[2]);

  fm.surfaces.push_back(std::move(s));
  fm.volumes.push_back(FacetVolume{1, "cracked_cube", "steel", {0}});

  C2D_CHECK(count_volume_open_edges(fm, 0) > 0);
  const std::size_t splits = seal_volume_tjunctions(fm, 0, 1e-5);
  C2D_CHECK(splits >= 1);
  C2D_CHECK(count_volume_open_edges(fm, 0) == 0);

  C2D_CHECK(volume_signed_volume(fm, 0) < 0.0);
  C2D_CHECK(orient_volumes_outward(fm) == 1);
  C2D_APPROX(volume_signed_volume(fm, 0), 1.0, 1e-12);
}

C2D_TEST("Global and local per-surface/per-volume mesh sizes stay 100% watertight") {
  geom::Model m;
  C2D_REQUIRE(m.set_shape(BRepPrimAPI_MakeBox(10.0, 10.0, 10.0).Shape()).is_ok());

  // 1. Global max_mesh_size = 2.5 enforces max_edge_length <= 2.5
  FacetingSpec global_spec;
  global_spec.max_mesh_size = 2.5;
  auto r_glob = facet_geom_model(m, global_spec);
  C2D_REQUIRE(r_glob.is_ok());
  C2D_CHECK(count_volume_open_edges(r_glob.value().model, 0) == 0);
  C2D_CHECK(r_glob.value().quality.max_edge_length <= 2.5001);
  C2D_APPROX(volume_signed_volume(r_glob.value().model, 0), 1000.0, 1e-6);

  // 2. Local per-surface max_mesh_size = 1.5 refines surface #1 conformally with 0 open edges
  FacetingSpec local_spec;
  local_spec.per_surface[m.surfaces()[0].id] = FacetingOverride{0.0, 0.0, 0.0, 1.5};
  auto r_loc = facet_geom_model(m, local_spec);
  C2D_REQUIRE(r_loc.is_ok());
  C2D_CHECK(count_volume_open_edges(r_loc.value().model, 0) == 0);
  C2D_CHECK(r_loc.value().quality.total_triangles > 40);
  C2D_APPROX(volume_signed_volume(r_loc.value().model, 0), 1000.0, 1e-6);
}
