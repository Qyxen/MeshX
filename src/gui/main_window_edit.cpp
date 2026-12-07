// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/main_window.hpp"

#include <QSet>
#include <algorithm>
#include <set>
#include <vector>

namespace meshx::gui {

void MainWindow::wire_edit_actions() {
  if (act_delete_) act_delete_->setEnabled(!app_state_.selection().volumes.empty());
  connect(viewport_, &ViewportWidget::delete_selected_requested,
          this, &MainWindow::on_delete_selected_volumes);
  connect(&app_state_, &AppState::selection_changed, this, [this](const SelectionState& s) {
    if (act_delete_) act_delete_->setEnabled(!s.volumes.empty() && worker_ == nullptr);
  });
}

void MainWindow::apply_post_delete_ui(const std::set<std::uint32_t>& sel,
                                      const std::set<std::uint32_t>& hidden,
                                      bool fit_camera) {
  watertight_state_ = -1;
  issue_entities_.clear();
  problem_errors_ = 0;
  problem_warnings_ = 0;
  app_state_.set_hidden(hidden);
  if (sel.empty()) app_state_.clear_selection();
  else app_state_.select_volumes(sel);
  mark_dirty(true);
  refresh_snapshot();
  refresh_volume_tree();
  refresh_fem_views();
  refresh_viewport(fit_camera);
  if (props_panel_) props_panel_->set_project_summary(snapshot_);
  if (materials_panel_) materials_panel_->refresh(snapshot_.volumes);
  if (act_delete_) {
    act_delete_->setEnabled(!app_state_.selection().volumes.empty() && worker_ == nullptr);
  }
}

void MainWindow::on_delete_selected_volumes() {
  const auto& sel = app_state_.selection().volumes;
  if (sel.empty()) {
    if (toast_) toast_->show_message("Select one or more volumes first", false);
    return;
  }
  std::vector<std::uint32_t> ids(sel.begin(), sel.end());
  QString cmd = "delete";
  for (std::uint32_t id : ids) cmd += " " + QString::number(id);
  execute_delete_volumes(ids, cmd, false);
}

void MainWindow::delete_volumes_cmd(const QStringList& toks,
                                      const QString& raw_cmd,
                                      bool from_console) {
  std::vector<std::uint32_t> ids;
  if (toks.size() >= 2) {
    for (int i = 1; i < toks.size(); ++i) {
      bool ok = false;
      const std::uint32_t id = toks[i].toUInt(&ok);
      if (!ok || id == 0) {
        command_dock_->log_error("Invalid volume ID: " + toks[i]);
        if (!from_console) command_dock_->echo_command(raw_cmd, false);
        return;
      }
      ids.push_back(id);
    }
  } else {
    const auto& sel = app_state_.selection().volumes;
    ids.assign(sel.begin(), sel.end());
  }
  if (ids.empty()) {
    command_dock_->log_error("No volumes selected to delete.");
    if (!from_console) command_dock_->echo_command(raw_cmd, false);
    return;
  }
  execute_delete_volumes(ids, raw_cmd, from_console);
}

void MainWindow::execute_delete_volumes(const std::vector<std::uint32_t>& ids,
                                          const QString& raw_cmd,
                                          bool from_console) {
  if (worker_ != nullptr) {
    command_dock_->log_error("Cannot delete volumes while a background task is running.");
    if (!from_console) command_dock_->echo_command(raw_cmd, false);
    return;
  }

  std::set<std::uint32_t> live_vols;
  for (const auto& v : snapshot_.volumes) live_vols.insert(v.id);
  std::vector<std::uint32_t> valid_ids;
  for (std::uint32_t id : ids) {
    if (live_vols.count(id) != 0) valid_ids.push_back(id);
  }
  if (valid_ids.empty()) {
    command_dock_->log_error("Specified volume ID(s) not found.");
    if (!from_console) command_dock_->echo_command(raw_cmd, false);
    return;
  }

  const auto before_cp = project_.capture_checkpoint();
  const auto before_sel = app_state_.selection().volumes;
  const auto before_hidden = app_state_.selection().hidden;

  const std::size_t removed = project_.delete_volumes(valid_ids);
  if (removed == 0) {
    command_dock_->log_error("No volumes were deleted.");
    if (!from_console) command_dock_->echo_command(raw_cmd, false);
    return;
  }

  const auto after_cp = project_.capture_checkpoint();
  std::set<std::uint32_t> after_hidden = before_hidden;
  for (std::uint32_t id : valid_ids) after_hidden.erase(id);

  apply_post_delete_ui({}, after_hidden, false);

  push_metadata_undo(
      QString("Delete %1 Volume(s)").arg(removed),
      [this, before_cp, before_sel, before_hidden] {
        if (project_.restore_checkpoint(before_cp)) {
          apply_post_delete_ui(before_sel, before_hidden, false);
          show_status_text("Undid volume deletion");
        }
      },
      [this, after_cp, after_hidden] {
        if (project_.restore_checkpoint(after_cp)) {
          apply_post_delete_ui({}, after_hidden, false);
          show_status_text("Deleted volume(s)");
        }
      });

  command_dock_->log_info(QString("Deleted %1 volume(s)").arg(removed));
  if (!from_console) command_dock_->echo_command(raw_cmd, true);
  if (toast_) {
    toast_->show_message(QString("Deleted %1 volume(s) (Ctrl+Z to undo)").arg(removed), false);
  }
  show_status_text(QString("Deleted %1 volume(s)").arg(removed));
}

}  // namespace meshx::gui
