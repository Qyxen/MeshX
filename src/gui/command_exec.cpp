// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/command_exec.hpp"

#include <QStatusBar>

#include <memory>

#include "cad2dagmc/gui/main_window.hpp"

namespace cad2dagmc::gui {

QStringList split_command_tokens(const QString& line) {
  QStringList tokens;
  QString cur;
  QChar quote;
  bool in_token = false;
  for (int i = 0; i < line.size(); ++i) {
    const QChar ch = line[i];
    if (!quote.isNull()) {
      if (ch == quote) quote = QChar();
      else cur.append(ch);
      continue;
    }
    if (ch == '"' || ch == '\'') { quote = ch; in_token = true; continue; }
    if (ch.isSpace()) {
      if (in_token) { tokens.append(cur); cur.clear(); in_token = false; }
      continue;
    }
    cur.append(ch);
    in_token = true;
  }
  if (in_token) tokens.append(cur);
  return tokens;
}

QString quote_command_arg(const QString& arg) {
  return (arg.isEmpty() || arg.contains(' ') || arg.contains('\t')) ? ("\"" + arg + "\"") : arg;
}

QString command_help_text() {
  return QStringLiteral(
      "cad2dagmc> Commands:\n"
      "  import <path>                      Import CAD/DAGMC/mesh (STEP/IGES/BREP/H5M/VTK/STL/OBJ/OFF/PLY)\n"
      "  heal [tol]                         Heal geometry (default tol from panel)\n"
      "  imprint [fuzzy] [policy]           Imprint & merge (policy: error|priority|split|ignore)\n"
      "  material <glob> <mat>              Assign material by volume name glob\n"
      "  material id <vol_id> <mat>         Assign material to a specific volume ID\n"
      "  bc plane <px> <py> <pz> <nx> <ny> <nz> <kind>  Assign BC to surfaces on a plane\n"
      "  graveyard [margin] [thickness]     Enable graveyard bounding shell\n"
      "  meshsize <min> <max>               Set global min/max mesh size (0=auto)\n"
      "  meshsize vol|surf <id> <min> <max> Set local mesh size override for volume/surface\n"
      "  meshsize clear                     Clear all local mesh size overrides\n"
      "  facet [defl] [ang] [min] [max]     Run shared-edge watertight faceting\n"
      "  verify [ray_samples]               Run watertight/overlap/ray verification\n"
      "  export <path.h5m>                  Export watertight DAGMC .h5m file\n"
      "  run_all                            Run heal -> imprint -> facet -> verify\n"
      "  volumes                            List volumes, materials, and volumes\n"
      "  surfaces                           List surface count and boundary conditions\n"
      "  fit                                Fit 3D camera to model\n"
      "  wireframe [on|off]                 Toggle wireframe rendering\n"
      "  xray [on|off]                      Toggle X-ray transparency\n"
      "  view <iso|front|back|left|right|top|bottom>  Set standard camera view\n"
      "  colorby <volume|material|status|bc> Color mesh by volume, material, status, or BC\n"
      "  clip <off|x|y|z> [0..1]            Toggle section/clipping plane\n"
      "  grid <on|off>                      Toggle ground reference grid\n"
      "  ortho <on|off>                     Toggle orthographic projection\n"
      "  select <id> | hide <id> | isolate <id> | show [all]  Selection & visibility\n"
      "  theme <light|dark>                 Switch Light/Dark UI theme\n"
      "  clear                              Clear console output\n"
      "  help                               Show this command reference");
}

QStringList known_command_names() {
  return {
      "import", "heal", "imprint", "material", "bc", "graveyard", "meshsize",
      "facet", "verify", "export", "run_all", "volumes", "surfaces",
      "fit", "wireframe", "xray", "view", "colorby", "clip", "grid", "ortho",
      "select", "hide", "isolate", "show", "theme", "clear", "help",
  };
}

bool is_mutating_command(const QString& cmd_name) {
  static const QStringList kMut = {
      "import", "heal", "imprint", "material", "bc", "graveyard",
      "meshsize", "facet", "verify", "export", "run_all",
  };
  return kMut.contains(cmd_name.toLower());
}

void MainWindow::execute_command(const QString& raw, bool from_console) {
  const QString trimmed = raw.trimmed();
  if (trimmed.isEmpty() || trimmed.startsWith('#')) return;

  const QStringList toks = split_command_tokens(trimmed);
  if (toks.isEmpty()) return;
  const QString cmd = toks[0].toLower();

  if (worker_ && is_mutating_command(cmd)) {
    command_dock_->log_error(
        "Busy: wait for the current operation to finish before running '" + cmd + "'.");
    return;
  }

  auto finish_sync = [&](bool ok, const QString& info = QString()) {
    if (!info.isEmpty()) {
      if (ok) command_dock_->log_info(info);
      else command_dock_->log_error(info);
    }
    if (!from_console) command_dock_->echo_command(trimmed, ok);
  };

  if (cmd == "help") {
    finish_sync(true, command_help_text());
    return;
  }
  if (cmd == "clear") {
    command_dock_->clear_console();
    return;
  }
  if (cmd == "fit") {
    viewport_->fit_view();
    finish_sync(true);
    return;
  }
  if (cmd == "wireframe") {
    const bool on = (toks.size() >= 2) ? (toks[1].toLower() == "on" || toks[1] == "1")
                                       : !act_wire_->isChecked();
    act_wire_->blockSignals(true);
    act_wire_->setChecked(on);
    act_wire_->blockSignals(false);
    viewport_->set_wireframe(on);
    finish_sync(true);
    return;
  }
  if (cmd == "xray") {
    const bool on = (toks.size() >= 2) ? (toks[1].toLower() == "on" || toks[1] == "1")
                                       : !act_xray_->isChecked();
    act_xray_->blockSignals(true);
    act_xray_->setChecked(on);
    act_xray_->blockSignals(false);
    viewport_->set_xray(on);
    finish_sync(true);
    return;
  }
  if (cmd == "view") {
    const QString v = (toks.size() >= 2) ? toks[1].toLower() : "iso";
    if (v == "iso") viewport_->set_standard_view(45, 30);
    else if (v == "front") viewport_->set_standard_view(0, 0);
    else if (v == "back") viewport_->set_standard_view(180, 0);
    else if (v == "left") viewport_->set_standard_view(-90, 0);
    else if (v == "right") viewport_->set_standard_view(90, 0);
    else if (v == "top") viewport_->set_standard_view(0, 89);
    else if (v == "bottom") viewport_->set_standard_view(0, -89);
    else {
      finish_sync(false, "Unknown view: " + v);
      return;
    }
    finish_sync(true);
    return;
  }
  if (cmd == "theme") {
    const QString t = (toks.size() >= 2) ? toks[1].toLower() : "";
    if (t == "light") apply_theme(ThemeMode::Light);
    else if (t == "dark") apply_theme(ThemeMode::Dark);
    else {
      finish_sync(false, "Usage: theme <light|dark>");
      return;
    }
    finish_sync(true);
    return;
  }
  if (cmd == "colorby") {
    const QString m = (toks.size() >= 2) ? toks[1].toLower() : "";
    if (m == "volume") viewport_->set_color_by(ColorByMode::Volume);
    else if (m == "material") viewport_->set_color_by(ColorByMode::Material);
    else if (m == "status") viewport_->set_color_by(ColorByMode::Status);
    else if (m == "bc") viewport_->set_color_by(ColorByMode::BoundaryCondition);
    else {
      finish_sync(false, "Usage: colorby <volume|material|status|bc>");
      return;
    }
    finish_sync(true);
    return;
  }
  if (cmd == "clip") {
    const QString ax = (toks.size() >= 2) ? toks[1].toLower() : "off";
    const float pos = (toks.size() >= 3) ? toks[2].toFloat() : 0.5f;
    if (ax == "off" || ax == "none") viewport_->set_clip_plane(ClipAxis::None, pos);
    else if (ax == "x") viewport_->set_clip_plane(ClipAxis::X, pos);
    else if (ax == "y") viewport_->set_clip_plane(ClipAxis::Y, pos);
    else if (ax == "z") viewport_->set_clip_plane(ClipAxis::Z, pos);
    else {
      finish_sync(false, "Usage: clip <off|x|y|z> [0..1]");
      return;
    }
    finish_sync(true);
    return;
  }
  if (cmd == "grid") {
    const bool on = (toks.size() >= 2) ? (toks[1].toLower() == "on" || toks[1] == "1") : true;
    viewport_->set_show_grid(on);
    finish_sync(true);
    return;
  }
  if (cmd == "ortho") {
    const bool on = (toks.size() >= 2) ? (toks[1].toLower() == "on" || toks[1] == "1") : true;
    viewport_->set_orthographic(on);
    finish_sync(true);
    return;
  }
  if (cmd == "select") {
    std::set<std::uint32_t> sel;
    for (int i = 1; i < toks.size(); ++i) sel.insert(toks[i].toUInt());
    viewport_->set_selected_volumes(sel);
    sync_selection_to_tree(sel);
    update_properties_panel(sel);
    finish_sync(true);
    return;
  }
  if (cmd == "hide") {
    if (toks.size() >= 2) {
      auto hidden = viewport_->hidden_volumes();
      for (int i = 1; i < toks.size(); ++i) hidden.insert(toks[i].toUInt());
      viewport_->set_hidden_volumes(hidden);
      sync_visibility_to_tree(hidden);
    } else {
      viewport_->hide_selected();
    }
    finish_sync(true);
    return;
  }
  if (cmd == "isolate") {
    if (toks.size() >= 2) {
      viewport_->set_selected_volumes({toks[1].toUInt()});
    }
    viewport_->isolate_selected();
    finish_sync(true);
    return;
  }
  if (cmd == "show") {
    viewport_->show_all_volumes();
    finish_sync(true);
    return;
  }
  if (cmd == "volumes") {
    const auto& vols = snapshot_.volumes;
    QString out = QString("Volumes (%1):").arg(vols.size());
    for (const auto& v : vols) {
      out += QString("\n  #%1  %2  mat=%3  vol=%4")
                 .arg(v.id)
                 .arg(QString::fromStdString(v.name))
                 .arg(v.material.empty() ? "<unassigned>" : QString::fromStdString(v.material))
                 .arg(v.volume, 0, 'g', 5);
    }
    finish_sync(true, out);
    return;
  }
  if (cmd == "surfaces") {
    const auto& surfs = snapshot_.surfaces;
    int with_bc = 0;
    for (const auto& s : surfs) {
      if (!s.bc.empty()) ++with_bc;
    }
    finish_sync(true, QString("Surfaces: %1 total (%2 with boundary conditions)")
                          .arg(surfs.size())
                          .arg(with_bc));
    return;
  }
  if (cmd == "material") {
    if (toks.size() >= 4 && toks[1].toLower() == "id") {
      const std::uint32_t vid = toks[2].toUInt();
      const std::size_t n = project_.assign_material({vid}, toks[3].toStdString(), true);
      refresh_snapshot();
      refresh_volume_tree();
      refresh_viewport_colors();
      finish_sync(n > 0, QString("Assigned '%1' to volume #%2.").arg(toks[3]).arg(vid));
      return;
    }
    if (toks.size() >= 3) {
      const std::size_t n = project_.assign_material_by_glob(
          toks[1].toStdString(), toks[2].toStdString(), true);
      refresh_snapshot();
      refresh_volume_tree();
      refresh_viewport_colors();
      finish_sync(true, QString("Assigned '%1' to %2 volume(s).").arg(toks[2]).arg(n));
      return;
    }
    finish_sync(false, "Usage: material <glob> <mat>  OR  material id <id> <mat>");
    return;
  }
  if (cmd == "bc") {
    if (toks.size() >= 9 && toks[1].toLower() == "plane") {
      const Vec3 pt{toks[2].toDouble(), toks[3].toDouble(), toks[4].toDouble()};
      const Vec3 nm{toks[5].toDouble(), toks[6].toDouble(), toks[7].toDouble()};
      const std::size_t n = project_.assign_bc_by_plane(pt, nm, toks[8].toStdString());
      refresh_snapshot();
      refresh_viewport_colors();
      finish_sync(true, QString("Assigned BC '%1' to %2 surface(s).").arg(toks[8]).arg(n));
      return;
    }
    finish_sync(false, "Usage: bc plane <px> <py> <pz> <nx> <ny> <nz> <kind>");
    return;
  }
  if (cmd == "graveyard") {
    graveyard_margin_ = (toks.size() >= 2) ? toks[1].toDouble() : graveyard_margin_;
    graveyard_thickness_ = (toks.size() >= 3) ? toks[2].toDouble() : graveyard_thickness_;
    project_.enable_graveyard(graveyard_margin_, 0.0, graveyard_thickness_);
    graveyard_cb_->blockSignals(true);
    graveyard_cb_->setChecked(true);
    graveyard_cb_->blockSignals(false);
    if (graveyard_margin_sb_) graveyard_margin_sb_->setValue(graveyard_margin_);
    if (graveyard_thick_sb_) graveyard_thick_sb_->setValue(graveyard_thickness_);
    viewport_->set_graveyard_preview(true, graveyard_margin_, graveyard_thickness_);
    finish_sync(true, QString("Graveyard enabled (margin=%1, thickness=%2).")
                          .arg(graveyard_margin_)
                          .arg(graveyard_thickness_));
    return;
  }
  if (cmd == "import") {
    if (toks.size() < 2) {
      finish_sync(false, "Usage: import <path>");
      return;
    }
    open_cad_file(toks[1]);
    return;
  }
  if (cmd == "heal") {
    const double tol = (toks.size() >= 2) ? toks[1].toDouble() : heal_tol_->value();
    heal_tol_->setValue(tol);
    run_async_task(
        "Healing geometry...",
        [this, tol](ProgressSink, CancelToken) -> Status { return project_.heal(tol); },
        [this, trimmed, from_console](bool ok, const QString& err) {
          if (!ok) {
            command_dock_->log_error("Heal failed: " + err);
            if (!from_console) command_dock_->echo_command(trimmed, false);
            return;
          }
          refresh_volume_tree();
          command_dock_->log_info("Heal complete.");
          if (!from_console) command_dock_->echo_command(trimmed, true);
        });
    return;
  }
  if (cmd == "imprint") {
    const double fuzzy = (toks.size() >= 2) ? toks[1].toDouble() : imprint_fuzzy_->value();
    const QString policy = (toks.size() >= 3) ? toks[2] : overlap_policy_->currentText();
    imprint_fuzzy_->setValue(fuzzy);
    run_async_task(
        "Imprinting & merging...",
        [this, fuzzy, p = policy.toStdString()](ProgressSink sink, CancelToken cancel) -> Status {
          return project_.imprint(fuzzy, p, sink, cancel);
        },
        [this, trimmed, from_console](bool ok, const QString& err) {
          if (!ok) {
            command_dock_->log_error("Imprint failed: " + err);
            if (!from_console) command_dock_->echo_command(trimmed, false);
            return;
          }
          refresh_volume_tree();
          command_dock_->log_info(QString("Imprint & merge complete (%1 surfaces).")
                                      .arg(snapshot_.surfaces.size()));
          if (!from_console) command_dock_->echo_command(trimmed, true);
        },
        /*cancellable=*/true, /*determinate=*/true);
    return;
  }
  if (cmd == "meshsize") {
    if (toks.size() >= 2 && toks[1].toLower() == "clear") {
      project_.clear_mesh_size_overrides();
      refresh_snapshot();
      finish_sync(true, "Cleared all local mesh size overrides.");
      return;
    }
    if (toks.size() >= 5 && (toks[1].toLower() == "vol" || toks[1].toLower() == "surf")) {
      const std::uint32_t id = toks[2].toUInt();
      const double mn = toks[3].toDouble();
      const double mx = toks[4].toDouble();
      if (toks[1].toLower() == "vol") project_.set_volume_mesh_size(id, mn, mx);
      else project_.set_surface_mesh_size(id, mn, mx);
      refresh_snapshot();
      finish_sync(true, QString("Set local mesh size on %1 #%2 (min=%3, max=%4).")
                            .arg(toks[1]).arg(id).arg(mn).arg(mx));
      return;
    }
    if (toks.size() >= 3) {
      min_mesh_size_->setValue(toks[1].toDouble());
      max_mesh_size_->setValue(toks[2].toDouble());
      finish_sync(true, QString("Set global mesh size (min=%1, max=%2).")
                            .arg(min_mesh_size_->value())
                            .arg(max_mesh_size_->value()));
      return;
    }
    finish_sync(false, "Usage: meshsize <min> <max> | meshsize vol|surf <id> <min> <max> | meshsize clear");
    return;
  }
  if (cmd == "facet") {
    const double defl = (toks.size() >= 2) ? toks[1].toDouble() : deflection_->value();
    const double ang = (toks.size() >= 3) ? toks[2].toDouble() : angular_deg_->value();
    const double mn = (toks.size() >= 4) ? toks[3].toDouble() : min_mesh_size_->value();
    const double mx = (toks.size() >= 5) ? toks[4].toDouble() : max_mesh_size_->value();
    deflection_->setValue(defl);
    angular_deg_->setValue(ang);
    min_mesh_size_->setValue(mn);
    max_mesh_size_->setValue(mx);
    run_async_task(
        "Faceting geometry...",
        [this, defl, ang, mn, mx](ProgressSink sink, CancelToken cancel) -> Status {
          return project_.facet(defl, ang, sink, cancel, mn, mx);
        },
        [this, trimmed, from_console](bool ok, const QString& err) {
          if (!ok) {
            command_dock_->log_error("Facet failed: " + err);
            if (!from_console) command_dock_->echo_command(trimmed, false);
            return;
          }
          refresh_viewport(/*fit_camera=*/false);
          command_dock_->log_info(QString("Faceting complete (%1 triangles).")
                                      .arg(project_.mesh_buffer().triangles.size()));
          if (!from_console) command_dock_->echo_command(trimmed, true);
        },
        /*cancellable=*/true, /*determinate=*/true);
    return;
  }
  if (cmd == "verify") {
    const std::size_t rays =
        (toks.size() >= 2) ? static_cast<std::size_t>(toks[1].toULongLong())
                           : static_cast<std::size_t>(ray_samples_->value());
    auto summary_holder = std::make_shared<api::VerifySummary>();
    run_async_task(
        "Verifying DAGMC model...",
        [this, rays, summary_holder](ProgressSink, CancelToken) -> Status {
          auto res = project_.verify(rays, 500, /*require_materials=*/false);
          if (res.is_err()) {
            return Status::err(res.error().code, res.error().message,
                               res.error().entity_id);
          }
          *summary_holder = std::move(res.value());
          return Status::ok();
        },
        [this, trimmed, from_console, summary_holder](bool ok, const QString& err) {
          if (!ok) {
            command_dock_->log_error("Verify failed: " + err);
            if (!from_console) command_dock_->echo_command(trimmed, false);
            return;
          }
          refresh_viewport(/*fit_camera=*/false);
          command_dock_->set_verify_summary(*summary_holder);
          command_dock_->log_info(QString::fromStdString(summary_holder->text_report));
          if (cmd_dock_) cmd_dock_->show();
          if (!from_console) command_dock_->echo_command(trimmed, true);
        },
        /*cancellable=*/false, /*determinate=*/false);
    return;
  }
  if (cmd == "export") {
    if (toks.size() < 2) {
      finish_sync(false, "Usage: export <path.h5m>");
      return;
    }
    const QString path = toks[1];
    run_async_task(
        "Exporting " + path + "...",
        [this, p = path.toStdString()](ProgressSink, CancelToken) -> Status {
          return project_.export_dagmc(p);
        },
        [this, trimmed, from_console, path](bool ok, const QString& err) {
          if (!ok) {
            command_dock_->log_error("Export failed: " + err);
            if (!from_console) command_dock_->echo_command(trimmed, false);
            return;
          }
          command_dock_->log_info("Exported DAGMC file: " + path);
          statusBar()->showMessage("Exported " + path, 4000);
          if (!from_console) command_dock_->echo_command(trimmed, true);
        },
        /*cancellable=*/false, /*determinate=*/false);
    return;
  }
  if (cmd == "run_all") {
    enqueue_commands({"heal", "imprint", "facet", "verify"});
    return;
  }

  finish_sync(false, "Unknown command: '" + cmd + "'. Type 'help' for available commands.");
}

}  // namespace cad2dagmc::gui
