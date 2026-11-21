// SPDX-License-Identifier: BSD-3-Clause
#include <QApplication>

#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>

#include "cad2dagmc/api/project.hpp"
#include "cad2dagmc/gui/command_dock.hpp"
#include "cad2dagmc/gui/command_exec.hpp"
#include "cad2dagmc/gui/diagnostics_panel.hpp"
#include "cad2dagmc/gui/icons.hpp"
#include "cad2dagmc/gui/materials_panel.hpp"
#include "cad2dagmc/gui/properties_panel.hpp"
#include "cad2dagmc/gui/theme.hpp"
#include "cad2dagmc/gui/viewport_hud.hpp"
#include "cad2dagmc/gui/viewport_scene.hpp"
#include "cad2dagmc/render/camera.hpp"

namespace {

using namespace cad2dagmc;
using namespace cad2dagmc::gui;

void test_theme_and_icons() {
  const QString light = build_stylesheet(ThemeMode::Light);
  const QString dark = build_stylesheet(ThemeMode::Dark);
  assert(!light.isEmpty());
  assert(!dark.isEmpty());
  assert(light != dark);

  const QColor lc = icon_color_for_theme(ThemeMode::Light);
  const QColor dc = icon_color_for_theme(ThemeMode::Dark);
  assert(lc != dc);

  for (IconId id : {IconId::AppLogo, IconId::Import, IconId::RunAll,
                    IconId::Verify, IconId::Export, IconId::ThemeToggle}) {
    const QIcon icon = make_icon(id, lc, 24);
    assert(!icon.isNull());
  }
}

void test_command_parser() {
  const QStringList toks = split_command_tokens("import \"my model/fuel pin.step\"");
  assert(toks.size() == 2);
  assert(toks[0] == "import");
  assert(toks[1] == "my model/fuel pin.step");
  assert(quote_command_arg("a b.step") == "\"a b.step\"");
  assert(quote_command_arg("box.step") == "box.step");
  assert(command_help_text().contains("cad2dagmc>"));
}

void test_viewport_scene_and_picking() {
  api::MeshBuffer mesh;
  mesh.nodes = {{0, 0, 0}, {10, 0, 0}, {0, 10, 0}};
  mesh.triangles = {{0, 1, 2}};
  mesh.tri_volume_ids = {7};
  mesh.tri_surface_ids = {11};

  const std::map<std::uint32_t, std::string> mats = {{7, "steel"}};
  const std::map<std::uint32_t, std::string> bcs = {{11, "reflecting"}};

  for (ColorByMode mode : {ColorByMode::Volume, ColorByMode::Material,
                           ColorByMode::Status, ColorByMode::BoundaryCondition}) {
    auto bufs = build_scene_buffers(mesh, mode, mats, bcs);
    assert(bufs.triangles.size() == 27);
  }
  auto hidden = build_scene_buffers(mesh, ColorByMode::Volume, mats, bcs, {}, {7}, 0);
  assert(hidden.triangles.empty());

  auto grid = build_ground_grid(BBox{{0, 0, 0}, {10, 10, 10}}, false);
  assert(!grid.empty());
  auto gy = build_graveyard_wireframe(BBox{{0, 0, 0}, {10, 10, 10}}, 0.2, 5.0);
  assert(gy.size() == 24 * 2 * 9);  // 2 boxes * 12 edges * 2 verts * 9 floats

  const PickResult hit = pick_mesh_ray(mesh, {2, 2, 5}, {0, 0, -1}, {}, false, {0, 0, 0, 0});
  assert(hit.hit);
  assert(hit.volume_id == 7);
  assert(hit.surface_id == 11);

  const PickResult clipped =
      pick_mesh_ray(mesh, {2, 2, 5}, {0, 0, -1}, {}, true, {-1, 0, 0, 1.0});
  assert(!clipped.hit);

  // Dynamic cursor-centered zooming shifts target toward the pointed anchor
  render::OrbitCamera cam;
  cam.fit_bbox(BBox{{0, 0, 0}, {10, 10, 10}});
  const Vec3 before = cam.target();
  const Vec3 anchor{9.0, 8.0, 7.0};
  cam.zoom_towards(2.0f, anchor);
  assert(length(cam.target() - anchor) < length(before - anchor));
}

void test_h5m_import_and_retag() {
  const auto tmp_dir = std::filesystem::temp_directory_path() / "cad2dagmc_gui_h5m_test";
  std::filesystem::create_directories(tmp_dir);
  const auto stl_path = tmp_dir / "tet.stl";
  const auto h5m_path = tmp_dir / "tet.h5m";

  // Create a simple watertight tetrahedron ASCII STL, convert to .h5m, then import .h5m
  {
    FILE* f = std::fopen(stl_path.string().c_str(), "w");
    assert(f != nullptr);
    std::fputs(
        "solid tet\n"
        "facet normal 0 0 -1\n outer loop\n  vertex 0 0 0\n  vertex 0 1 0\n  vertex 1 0 0\n endloop\nendfacet\n"
        "facet normal 0 -1 0\n outer loop\n  vertex 0 0 0\n  vertex 1 0 0\n  vertex 0 0 1\n endloop\nendfacet\n"
        "facet normal -1 0 0\n outer loop\n  vertex 0 0 0\n  vertex 0 0 1\n  vertex 0 1 0\n endloop\nendfacet\n"
        "facet normal 1 1 1\n outer loop\n  vertex 1 0 0\n  vertex 0 1 0\n  vertex 0 0 1\n endloop\nendfacet\n"
        "endsolid tet\n",
        f);
    std::fclose(f);
  }

  api::Project writer;
  assert(writer.import_cad(stl_path.string()).is_ok());
  assert(writer.assign_material_by_glob("*", "steel", true) == 1);
  assert(writer.export_dagmc(h5m_path.string()).is_ok());

  api::Project reader;
  assert(reader.import_cad(h5m_path.string()).is_ok());
  assert(reader.has_facets());
  assert(!reader.has_geometry());
  assert(reader.volumes().size() == 1);
  assert(reader.volumes()[0].material == "steel");
  assert(reader.surfaces().size() == 1);
  assert(reader.mesh_buffer().triangles.size() == 4);
  assert(reader.assign_material({reader.volumes()[0].id}, "water", true) == 1);
  assert(reader.volumes()[0].material == "water");

  // Also test .vtk export + .vtk re-import!
  const auto vtk_path = tmp_dir / "tet.vtk";
  assert(reader.export_dagmc(h5m_path.string(), vtk_path.string()).is_ok());
  api::Project vtk_reader;
  assert(vtk_reader.import_cad(vtk_path.string()).is_ok());
  assert(vtk_reader.has_facets());
  assert(vtk_reader.mesh_buffer().triangles.size() == 4);
}

void test_offscreen_widgets() {
  CommandDockWidget cmd_dock;
  cmd_dock.log_info("Ready");
  cmd_dock.echo_command("fit", true);

  api::VerifySummary summary;
  summary.passed = true;
  summary.watertight = true;
  summary.total_volumes = 2;
  summary.total_surfaces = 12;
  summary.total_triangles = 240;
  summary.text_report = "Watertight: YES";
  summary.issues.push_back({"WARN", "UNASSIGNED_MAT", 2, {1, 2, 3}, "Volume 2 has no material"});
  cmd_dock.set_verify_summary(summary);

  MaterialsPanel mat_panel;
  api::VolumeSummary v1{1, "fuel", "UO2", {}, 12.5, {{0, 0, 0}, {2, 2, 2}}};
  api::VolumeSummary v2{2, "clad", "", {}, 4.2, {{0, 0, 0}, {3, 3, 3}}};
  mat_panel.refresh({v1, v2});

  PropertiesPanel props;
  props.set_selection({v1}, 6);
  props.set_selection({v1, v2}, 10);
  props.set_selection({}, 0);

  ViewportHud hud;
  hud.set_dark_theme(true);
  hud.set_dark_theme(false);
}

}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  test_theme_and_icons();
  test_command_parser();
  test_viewport_scene_and_picking();
  test_h5m_import_and_retag();
  test_offscreen_widgets();
  std::cout << "test_gui_widgets: all checks passed\n";
  return 0;
}
