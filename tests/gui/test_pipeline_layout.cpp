// SPDX-License-Identifier: BSD-3-Clause
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QStackedWidget>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>

#include "meshx/gui/collapsible_card.hpp"
#include "meshx/gui/fem_pipeline_panel.hpp"
#include "meshx/gui/main_window.hpp"
#include "meshx/gui/properties_panel.hpp"
#include "meshx/gui/conda_env_dialog.hpp"
#include "meshx/gui/viewport_hud.hpp"

#define PIPE_REQUIRE(cond)                                                     \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #cond "\n"; \
      std::exit(1);                                                            \
    }                                                                          \
  } while (0)

using namespace meshx::gui;

namespace {

void check_card_fits_viewport(CollapsibleCard* card, QScrollArea* scroll,
                              const char* wb, int step_idx) {
  const int vp_w = scroll->viewport()->width();
  const int panel_w = scroll->widget()->width();
  if (panel_w > vp_w || card->x() + card->width() > vp_w ||
      card->minimumSizeHint().width() > vp_w) {
    std::cerr << wb << " step " << (step_idx + 1) << " overflow: vp_w=" << vp_w
              << " panel_w=" << panel_w << " card_w=" << card->width()
              << " card_min_w=" << card->minimumSizeHint().width() << "\n";
    PIPE_REQUIRE(false);
  }

  for (QWidget* w : card->findChildren<QWidget*>()) {
    if (!w->isVisible()) continue;
    const int right_x = w->mapTo(card, QPoint(w->width(), 0)).x();
    if (right_x > card->width() + 1) {
      std::cerr << wb << " step " << (step_idx + 1) << " child clipped: class="
                << w->metaObject()->className() << " right_x=" << right_x
                << " card_w=" << card->width() << "\n";
      PIPE_REQUIRE(false);
    }
    if (auto* btn = qobject_cast<QPushButton*>(w)) {
      if (btn->objectName() != "StepCardToggle" && btn->width() + 2 < btn->sizeHint().width()) {
        std::cerr << wb << " step " << (step_idx + 1) << " button squished: text="
                  << btn->text().toStdString() << " w=" << btn->width()
                  << " hint=" << btn->sizeHint().width() << "\n";
        PIPE_REQUIRE(false);
      }
    }
  }
}

void verify_workbench_pipeline(MainWindow& win,
                               int default_dock_w,
                               const std::array<CollapsibleCard*, 7>& cards,
                               QScrollArea* scroll,
                               const char* wb,
                               const std::function<void(int)>& on_step) {
  for (int i = 0; i < 7; ++i) {
    for (int j = 0; j < 7; ++j) cards[j]->set_expanded(j == i);
    if (on_step) on_step(i);
    QApplication::processEvents();
    if (win.pipeline_dock()->width() != default_dock_w) {
      std::cerr << wb << " step " << (i + 1) << " changed dock width from "
                << default_dock_w << " to " << win.pipeline_dock()->width() << "\n";
      PIPE_REQUIRE(false);
    }
    check_card_fits_viewport(cards[i], scroll, wb, i);
  }

  // Expand all steps simultaneously (forces vertical scrollbar) and verify default width holds.
  for (int j = 0; j < 7; ++j) cards[j]->set_expanded(true);
  QApplication::processEvents();
  PIPE_REQUIRE(win.pipeline_dock()->width() == default_dock_w);
  for (int j = 0; j < 7; ++j) check_card_fits_viewport(cards[j], scroll, wb, j);
}

void test_dagmc_and_fem_pipeline_default_width() {
  namespace fs = std::filesystem;
  const fs::path cfg = fs::temp_directory_path() / "meshx_pipe_layout_cfg";
  fs::remove_all(cfg);
  fs::create_directories(cfg);
  qputenv("XDG_CONFIG_HOME", cfg.string().c_str());

  MainWindow win;
  (void)win.grab();
  QApplication::processEvents();

  const int default_dock_w = win.pipeline_dock()->width();
  PIPE_REQUIRE(default_dock_w >= 285 && default_dock_w <= 300);

  // 1. DAGMC pipeline steps
  win.set_workbench(WorkbenchMode::Dagmc);
  QApplication::processEvents();
  auto* dagmc_scroll = qobject_cast<QScrollArea*>(win.pipeline_stack()->widget(0));
  PIPE_REQUIRE(dagmc_scroll != nullptr);
  verify_workbench_pipeline(
      win, default_dock_w, win.dagmc_step_cards(), dagmc_scroll, "DAGMC",
      [&](int step) {
        if (step == 4) {
          for (auto* cb : win.dagmc_step_cards()[4]->findChildren<QComboBox*>()) {
            if (const int idx = cb->findData("gmsh"); idx >= 0) cb->setCurrentIndex(idx);
          }
        }
      });

  // 2. FEM pipeline steps
  win.set_workbench(WorkbenchMode::Fem);
  (void)win.grab();
  QApplication::processEvents();
  auto* fem_scroll = win.fem_pipeline()->findChild<QScrollArea*>();
  PIPE_REQUIRE(fem_scroll != nullptr);
  verify_workbench_pipeline(
      win, default_dock_w, win.fem_pipeline()->step_cards(), fem_scroll, "FEM",
      [&](int step) {
        if (step == 5) {
          win.fem_pipeline()->local_target_mode_combo()->setCurrentIndex(1);
          QApplication::processEvents();
          PIPE_REQUIRE(win.pipeline_dock()->width() == default_dock_w);
          check_card_fits_viewport(win.fem_pipeline()->step_cards()[5], fem_scroll, "FEM-Region", 5);
          win.fem_pipeline()->local_target_mode_combo()->setCurrentIndex(0);
        }
      });

  // 3. Split / half-screen tiled window layout (e.g. 920x860 and 800x640)
  for (const QSize sz : {QSize(920, 860), QSize(800, 640)}) {
    win.set_workbench(WorkbenchMode::Dagmc);
    for (int j = 0; j < 7; ++j) win.dagmc_step_cards()[j]->set_expanded(j == 0);
    win.resize(sz);
    (void)win.grab();
    QApplication::processEvents();
    (void)win.grab();
    QApplication::processEvents();
    if (win.width() > sz.width() || win.height() > sz.height()) {
      std::cerr << "Split window refused size " << sz.width() << "x" << sz.height()
                << ": got " << win.width() << "x" << win.height()
                << " min=" << win.minimumSize().width() << "x" << win.minimumSize().height()
                << " hint=" << win.minimumSizeHint().width() << "x" << win.minimumSizeHint().height()
                << "\n";
      PIPE_REQUIRE(false);
    }
    PIPE_REQUIRE(win.explorer_dock()->x() >= 0);
    PIPE_REQUIRE(win.pipeline_dock()->x() + win.pipeline_dock()->width() <= win.width());
    PIPE_REQUIRE(win.viewport()->width() >= 200);
    PIPE_REQUIRE(win.main_toolbar()->width() <= win.width());
    PIPE_REQUIRE(win.statusBar()->width() <= win.width());
    check_card_fits_viewport(win.dagmc_step_cards()[0], dagmc_scroll, "Split-DAGMC", 0);
  }

  fs::remove_all(cfg);
}

void test_conda_env_dialog() {
  PIPE_REQUIRE(expected_conda_env_python("/opt/miniforge3/bin/conda", "meshx") ==
               "/opt/miniforge3/envs/meshx/bin/python");
  CondaEnvInstallSpec req;
  req.conda_exe = "/opt/miniforge3/bin/mamba";
  req.env_name = "meshx";
  const QString base_sh = build_conda_install_script(req);
  PIPE_REQUIRE(base_sh.contains("python=3.11") && base_sh.contains("cadquery"));
  PIPE_REQUIRE(base_sh.contains("pip install --upgrade gmsh"));
  PIPE_REQUIRE(!base_sh.contains("openmc") && !base_sh.contains("parastell"));

  CondaEnvInstallSpec opt = req;
  opt.opt_openmc = true;
  opt.opt_paramak = true;
  opt.opt_parastell = true;
  const QString full_sh = build_conda_install_script(opt);
  PIPE_REQUIRE(full_sh.contains("openmc") && full_sh.contains("paramak") &&
               full_sh.contains("parastell.git") && full_sh.contains("pymoab"));

  CondaEnvDialog dlg;
  dlg.resize(600, 520);
  (void)dlg.grab();
  QApplication::processEvents();
  PIPE_REQUIRE(dlg.width() <= 620 && dlg.height() <= 540);
  if (auto* tlbl = dlg.findChild<QLabel*>("TargetPythonLabel")) {
    PIPE_REQUIRE(tlbl->height() >= tlbl->fontMetrics().height());
  }
}

void test_mesh_counts_reporting() {
  PropertiesPanel props;
  ProjectSnapshot snap;
  snap.triangle_count = 420;
  snap.tet_count = 1337;
  props.set_workbench(WorkbenchMode::Dagmc);
  props.set_project_summary(snap);
  PIPE_REQUIRE(props.summary_triangles_text() == "420");
  PIPE_REQUIRE(props.summary_tetrahedra_text() == "1337");
  props.set_workbench(WorkbenchMode::Fem);
  PIPE_REQUIRE(props.summary_triangles_text() == "420");
  PIPE_REQUIRE(props.summary_tetrahedra_text() == "1337");

  meshx::api::VolumeSummary v1, v2;
  v1.id = 1; v1.name = "fw"; v1.volume = 10.0; v1.triangle_count = 120; v1.tet_count = 400;
  v2.id = 2; v2.name = "br"; v2.volume = 20.0; v2.triangle_count = 300; v2.tet_count = 937;
  props.set_selection({v1}, 6);
  PIPE_REQUIRE(props.current_page_index() == 1);
  PIPE_REQUIRE(props.volume_triangles_text() == "120" && props.volume_tetrahedra_text() == "400");
  props.set_selection({v1, v2}, 11);
  PIPE_REQUIRE(props.current_page_index() == 2);
  PIPE_REQUIRE(props.multi_triangles_text() == "420" && props.multi_tetrahedra_text() == "1337");
}

meshx::api::MeshBuffer make_box_mesh(double x0, double x1, double y0, double y1, double z0, double z1) {
  meshx::api::MeshBuffer mb;
  mb.nodes = {
      {x0, y0, z0}, {x1, y1, z0}, {x1, y0, z1},
      {x0, y1, z1},
  };
  mb.triangles = {{0, 1, 2}, {0, 3, 1}};
  mb.tri_volume_ids = {1, 1};
  return mb;
}

void test_clip_hud_controls() {
  MainWindow win;
  auto* vp = win.viewport();
  auto* hud = vp->findChild<ViewportHud*>();
  PIPE_REQUIRE(hud != nullptr);
  auto* axis = hud->findChild<QComboBox*>("clipAxis");
  auto* slider = hud->findChild<QSlider*>("clipPosition");
  auto* coord = hud->findChild<QDoubleSpinBox*>("clipCoordinate");
  auto* flip = hud->findChild<QToolButton*>("clipFlip");
  auto* off = hud->findChild<QToolButton*>("clipOff");
  PIPE_REQUIRE(axis && slider && coord && flip && off);

  // Idle flip is ignored and empty-bbox clipping disables numeric/slider inputs cleanly.
  vp->flip_clip_plane();
  PIPE_REQUIRE(!flip->isChecked());
  vp->set_clip_plane(ClipAxis::X, 0.5f);
  PIPE_REQUIRE(!hud->isHidden() && !slider->isEnabled() && !coord->isEnabled());

  // Non-empty bbox [-10, 30] x [-5, 15] x [0, 100]: typing off-grid cm preserves exact float pos.
  meshx::api::VolumeSummary vol;
  vol.id = 1;
  vol.name = "box";
  vol.material = "steel";
  vol.volume = 80000.0;
  vp->set_scene(make_box_mesh(-10.0, 30.0, -5.0, 15.0, 0.0, 100.0), {vol}, {}, false);
  PIPE_REQUIRE(slider->isEnabled() && coord->isEnabled());
  PIPE_REQUIRE(std::abs(coord->minimum() - (-10.0)) < 1e-6 && std::abs(coord->maximum() - 30.0) < 1e-6);
  PIPE_REQUIRE(std::abs(coord->value() - 10.0) < 1e-3);

  coord->setValue(3.125);  // (3.125 - (-10)) / 40 = 0.328125 (between slider ticks 328 and 329)
  PIPE_REQUIRE(std::abs(vp->clip_position() - 0.328125f) < 1e-5f);
  PIPE_REQUIRE(std::abs(coord->value() - 3.125) < 1e-4);

  slider->setValue(750);
  PIPE_REQUIRE(std::abs(vp->clip_position() - 0.75f) < 1e-4f);
  PIPE_REQUIRE(std::abs(coord->value() - 20.0) < 1e-2);

  axis->setCurrentIndex(axis->findData(static_cast<int>(ClipAxis::Z)));
  PIPE_REQUIRE(vp->clip_axis() == ClipAxis::Z);
  PIPE_REQUIRE(std::abs(coord->maximum() - 100.0) < 1e-6 && std::abs(coord->value() - 75.0) < 1e-2);

  // Replacing scene updates active HUD bounds immediately.
  vp->set_scene(make_box_mesh(-10.0, 30.0, -5.0, 15.0, 0.0, 200.0), {vol}, {}, false);
  PIPE_REQUIRE(std::abs(coord->maximum() - 200.0) < 1e-6 && std::abs(coord->value() - 150.0) < 1e-1);

  flip->click();
  PIPE_REQUIRE(flip->isChecked());
  flip->click();
  PIPE_REQUIRE(!flip->isChecked());

  off->click();
  PIPE_REQUIRE(vp->clip_axis() == ClipAxis::None && hud->isHidden());

  // Toolbar clip icon toggles directly without a dropdown menu and remembers last HUD axis.
  auto* tb = win.findChild<QToolBar*>("MainToolBar");
  PIPE_REQUIRE(tb != nullptr);
  QAction* clip_act = nullptr;
  for (QAction* a : tb->actions()) {
    if (a->text() == "Section Clip") {
      clip_act = a;
      break;
    }
  }
  PIPE_REQUIRE(clip_act != nullptr);
  auto* clip_btn = qobject_cast<QToolButton*>(tb->widgetForAction(clip_act));
  PIPE_REQUIRE(clip_btn != nullptr && clip_btn->menu() == nullptr);
  PIPE_REQUIRE(!clip_act->isChecked());
  clip_act->trigger();
  PIPE_REQUIRE(clip_act->isChecked() && vp->clip_axis() == ClipAxis::Z && !hud->isHidden());
  axis->setCurrentIndex(axis->findData(static_cast<int>(ClipAxis::X)));
  PIPE_REQUIRE(vp->clip_axis() == ClipAxis::X);
  off->click();
  PIPE_REQUIRE(!clip_act->isChecked() && vp->clip_axis() == ClipAxis::None && hud->isHidden());
  clip_act->trigger();
  PIPE_REQUIRE(clip_act->isChecked() && vp->clip_axis() == ClipAxis::X && !hud->isHidden());
  clip_act->trigger();
  PIPE_REQUIRE(!clip_act->isChecked() && vp->clip_axis() == ClipAxis::None && hud->isHidden());
}

}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  test_dagmc_and_fem_pipeline_default_width();
  test_conda_env_dialog();
  test_mesh_counts_reporting();
  test_clip_hud_controls();
  std::cout << "test_pipeline_layout: all checks passed\n";
  return 0;
}
