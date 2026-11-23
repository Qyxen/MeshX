// SPDX-License-Identifier: BSD-3-Clause
#include <QApplication>
#include <QElapsedTimer>

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <cstdlib>
#include <filesystem>
#include <iostream>

#include "meshx/api/project.hpp"
#include "meshx/dagmc/exodus_io.hpp"
#include "meshx/gui/main_window.hpp"
#include "meshx/gui/viewport_scene.hpp"

#define FEM_GUI_REQUIRE(cond)                                                  \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #cond "\n"; \
      std::exit(1);                                                            \
    }                                                                          \
  } while (0)

using namespace meshx;
using namespace meshx::gui;

namespace {

void wait_idle(MainWindow& win, int timeout_ms = 20000) {
  QElapsedTimer t;
  t.start();
  QApplication::processEvents();
  while ((win.is_busy()) && t.elapsed() < timeout_ms) {
    QApplication::processEvents();
  }
  QApplication::processEvents();
}

void test_workbench_switching_and_fem_slice() {
  namespace fs = std::filesystem;
  const fs::path tmp = fs::temp_directory_path() / "meshx_fem_gui_test";
  fs::remove_all(tmp);
  fs::create_directories(tmp);
  const fs::path brep_p = tmp / "two_boxes.brep";
  {
    BRep_Builder b;
    TopoDS_Compound comp;
    b.MakeCompound(comp);
    b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 4, 4, 4).Shape());
    b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(4, 0, 0), 4, 4, 4).Shape());
    BRepTools::Write(comp, brep_p.string().c_str());
  }

  MainWindow win;
  win.resize(1360, 840);
  (void)win.grab();
  QApplication::processEvents();

  win.set_workbench(WorkbenchMode::Dagmc);
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.workbench() == WorkbenchMode::Dagmc);
  FEM_GUI_REQUIRE(win.explorer_stack()->currentIndex() == 0);
  FEM_GUI_REQUIRE(win.pipeline_stack()->currentIndex() == 0);
  FEM_GUI_REQUIRE(win.act_run_dagmc()->isVisible());
  FEM_GUI_REQUIRE(!win.act_fem_mesh()->isVisible());

  win.open_cad_file(QString::fromStdString(brep_p.string()));
  wait_idle(win);
  FEM_GUI_REQUIRE(win.snapshot().volumes.size() == 2);

  // Switch to FEM workbench and confirm state + selection survive
  win.app_state()->select_volumes({1});
  win.set_workbench(WorkbenchMode::Fem);
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.workbench() == WorkbenchMode::Fem);
  FEM_GUI_REQUIRE(win.explorer_stack()->currentIndex() == 1);
  FEM_GUI_REQUIRE(win.pipeline_stack()->currentIndex() == 1);
  FEM_GUI_REQUIRE(!win.act_run_dagmc()->isVisible());
  FEM_GUI_REQUIRE(win.act_fem_mesh()->isVisible());
  FEM_GUI_REQUIRE(win.snapshot().volumes.size() == 2);
  FEM_GUI_REQUIRE(win.app_state()->selection().volumes.count(1) == 1);
  FEM_GUI_REQUIRE(win.fem_explorer()->blocks_tree()->topLevelItemCount() == 2);

  // Exercise FEM Explorer sets/fields, 3D meshing, quality audit, slice, & Exodus export
  if (api::is_gmsh_backend_available()) {
    win.execute_command("imprint 0 error", false);
    wait_idle(win);
    emit win.fem_explorer()->block_assign_requested(11, "fuel");
    emit win.fem_explorer()->sideset_from_plane_requested(0, 0.0, "x0_wall", "Dirichlet");
    emit win.fem_explorer()->sizing_field_requested("Volume", 1, 0.2, 1.8);
    FEM_GUI_REQUIRE(win.fem_explorer()->sidesets_tree()->topLevelItemCount() >= 1);

    emit win.fem_pipeline()->mesh_requested();
    wait_idle(win);
    FEM_GUI_REQUIRE(win.snapshot().tet_count > 10);
    FEM_GUI_REQUIRE(win.snapshot().fem_blocks.size() == 2);

    emit win.fem_pipeline()->verify_requested();
    wait_idle(win);

    // Trigger clip plane & quality map mode and verify tet slice geometry builds cleanly
    win.viewport()->set_color_by(ColorByMode::ElementBlock);
    win.viewport()->set_color_by(ColorByMode::FemQuality);
    win.viewport()->set_clip_plane(ClipAxis::X, 0.5f);
    QApplication::processEvents();

    win.execute_command("exportmesh " + QString::fromStdString((tmp / "gui_exp.msh").string()), false);
    wait_idle(win);
    FEM_GUI_REQUIRE(fs::exists(tmp / "gui_exp.msh"));

    api::MeshBuffer mbuf;
    mbuf.nodes = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    mbuf.tets = {{0, 1, 2, 3}};
    mbuf.tet_block_ids = {1};
    mbuf.tet_scaled_jacobians = {1.0};
    auto slice = build_tet_slice_buffers(mbuf, {1.0, 0.0, 0.0, -0.25}, true, {});
    FEM_GUI_REQUIRE(!slice.tris.empty());
    FEM_GUI_REQUIRE(!slice.edges.empty());
  }

  // Verify switching back to DAGMC preserves project
  win.set_workbench(WorkbenchMode::Dagmc);
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.explorer_stack()->currentIndex() == 0);
  FEM_GUI_REQUIRE(win.snapshot().volumes.size() == 2);

  fs::remove_all(tmp);
}

}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  test_workbench_switching_and_fem_slice();
  std::cout << "test_fem_gui: all checks passed\n";
  return 0;
}
