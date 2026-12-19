// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/viewport_widget.hpp"

#include <algorithm>
#include <cmath>

#include "meshx/gui/viewport_hud.hpp"

namespace meshx::gui {

double ViewportWidget::active_clip_world_coord() const {
  if (mesh_bbox_.empty()) return 0.0;
  if (clip_axis_ == ClipAxis::X) return mesh_bbox_.lo.x + clip_pos_ * (mesh_bbox_.hi.x - mesh_bbox_.lo.x);
  if (clip_axis_ == ClipAxis::Y) return mesh_bbox_.lo.y + clip_pos_ * (mesh_bbox_.hi.y - mesh_bbox_.lo.y);
  if (clip_axis_ == ClipAxis::Z) return mesh_bbox_.lo.z + clip_pos_ * (mesh_bbox_.hi.z - mesh_bbox_.lo.z);
  if (clip_axis_ == ClipAxis::View) return (clip_pos_ - 0.5) * mesh_bbox_.diagonal();
  return 0.0;
}

void ViewportWidget::set_clip_plane(ClipAxis axis, float normalized_pos) {
  clip_axis_ = axis;
  clip_pos_ = std::clamp(normalized_pos, 0.0f, 1.0f);
  clip_gizmo_dirty_ = true;
  tet_slice_dirty_ = true;
  double min_coord_cm = 0.0;
  double max_coord_cm = 0.0;
  if (!mesh_bbox_.empty()) {
    if (axis == ClipAxis::X) {
      min_coord_cm = mesh_bbox_.lo.x;
      max_coord_cm = mesh_bbox_.hi.x;
    } else if (axis == ClipAxis::Y) {
      min_coord_cm = mesh_bbox_.lo.y;
      max_coord_cm = mesh_bbox_.hi.y;
    } else if (axis == ClipAxis::Z) {
      min_coord_cm = mesh_bbox_.lo.z;
      max_coord_cm = mesh_bbox_.hi.z;
    } else if (axis == ClipAxis::View) {
      const double half_span = mesh_bbox_.diagonal() * 0.5;
      min_coord_cm = -half_span;
      max_coord_cm = half_span;
    }
  }
  hud_->set_clip_state(static_cast<int>(axis), static_cast<int>(std::lround(clip_pos_ * 1000.0f)),
                       active_clip_world_coord(), min_coord_cm, max_coord_cm, clip_flipped_);
  layout_hud();
  update();
  emit clip_axis_changed(axis);
}

void ViewportWidget::flip_clip_plane() {
  if (clip_axis_ == ClipAxis::None) return;
  clip_flipped_ = !clip_flipped_;
  tet_slice_dirty_ = true;
  set_clip_plane(clip_axis_, clip_pos_);
}

}  // namespace meshx::gui
