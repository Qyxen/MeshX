// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <cmath>
#include <filesystem>

#include "meshx/dagmc/dagmc_model.hpp"
#include "meshx/dagmc/h5m_writer.hpp"
#include "meshx/dagmc/materials.hpp"
#include "meshx/facet/shared_edge_facet.hpp"
#include "meshx/geom/imprint.hpp"
#include "meshx/geom/model.hpp"

using namespace meshx;

MESHX_TEST("Phase 5.1: MaterialRegistry validates names and 27-char DAGMC limit") {
  MaterialRegistry reg;
  MESHX_CHECK(reg.add({"EUROFER97", {0.7f, 0.7f, 0.7f}, "steel"}).is_ok());
  MESHX_CHECK(reg.add({"EUROFER97", {}, ""}).is_err());  // duplicate
  MESHX_CHECK(reg.add({"", {}, ""}).is_err());           // empty
  MESHX_CHECK(reg.add({"this_material_name_is_way_too_long_for_moab", {}, ""}).is_err());
  MESHX_CHECK(reg.find("EUROFER97") != nullptr);
}

MESHX_TEST("Phase 5.2 & 5.3: Assignment precedence, conflicts, and CAD mat: names") {
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2, 2, 2).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(2, 0, 0), 2, 2, 2).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(4, 0, 0), 2, 2, 2).Shape());

  geom::Model m;
  MESHX_REQUIRE(m.set_shape(comp).is_ok());
  m.volumes_mut()[0].name = "mat:UO2";
  m.volumes_mut()[1].name = "breeder_zone";
  m.volumes_mut()[2].name = "shield_outer";
  m.volumes_mut()[2].color = {0.8f, 0.1f, 0.1f};

  auto r1 = assign_from_cad_names(m);
  MESHX_CHECK(r1.assigned == 1);
  MESHX_CHECK(m.volumes()[0].material == "UO2");

  auto r2 = assign_material_by_glob(m, "breeder*", "Li4SiO4");
  MESHX_CHECK(r2.assigned == 1);

  // Conflict detected when overwrite=false
  auto conflict = assign_material_by_glob(m, "breeder*", "water", /*overwrite=*/false);
  MESHX_CHECK(conflict.conflicts.size() == 1);
  MESHX_CHECK(m.volumes()[1].material == "Li4SiO4");

  // Unassigned volume reported before color rule
  auto unassigned = find_unassigned_volumes(m);
  MESHX_REQUIRE(unassigned.size() == 1);
  MESHX_CHECK(unassigned[0] == m.volumes()[2].id);

  assign_material_by_color(m, {0.8f, 0.1f, 0.1f}, "steel");
  MESHX_CHECK(find_unassigned_volumes(m).empty());
}

MESHX_TEST("Phase 5.4, 5.6 & 5.7: Plane BCs, Graveyard, and H5M with provenance") {
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 4, 4, 4).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(4, 0, 0), 4, 4, 4).Shape());

  geom::Model m;
  MESHX_REQUIRE(m.set_shape(comp).is_ok());
  MESHX_REQUIRE(geom::imprint_and_merge(m).is_ok());

  // Exterior plane x = 0 gets Reflecting BC
  const std::size_t n_bc =
      assign_bc_by_plane(m, {0, 0, 0}, {1, 0, 0}, BoundaryKind::Reflecting);
  MESHX_CHECK(n_bc == 1);
  MESHX_CHECK(validate_boundary_conditions(m).is_ok());

  // Shared internal plane x = 4 should fail BC validation
  assign_bc_by_plane(m, {4, 0, 0}, {1, 0, 0}, BoundaryKind::Reflecting);
  MESHX_CHECK(validate_boundary_conditions(m).is_err());

  // Facet + add graveyard + write H5M
  auto fres = facet_occt_shared_edge(m.compound(), {0.05, 15.0, false, true},
                                     {"fuel", "shield"});
  MESHX_REQUIRE(fres.is_ok());
  FacetModel fm = std::move(fres.value().model);
  fm.surfaces[0].bc = "Reflecting";

  GraveyardOptions gopts;
  gopts.margin_abs = 2.0;
  gopts.thickness = 3.0;
  MESHX_REQUIRE(add_graveyard(fm, gopts).is_ok());
  // Duplicate graveyard rejected
  MESHX_CHECK(add_graveyard(fm, gopts).is_err());

  const std::uint32_t gidx = static_cast<std::uint32_t>(fm.volumes.size() - 1);
  MESHX_CHECK(count_volume_open_edges(fm, gidx) == 0);
  // Inner box is 12x8x8 = 768, outer box is 18x14x14 = 3528 -> shell = 2760
  MESHX_APPROX(volume_signed_volume(fm, gidx), 2760.0, 1e-4);

  DagmcModel dm = make_dagmc_model(std::move(fm));
  const auto out_path =
      std::filesystem::temp_directory_path() / "meshx_phase5_test.h5m";
  MESHX_CHECK(write_h5m(dm, out_path.string()).is_ok());
  std::filesystem::remove(out_path);
}
