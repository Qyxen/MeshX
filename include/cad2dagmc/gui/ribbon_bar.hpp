// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QButtonGroup>
#include <QTabWidget>
#include <QToolButton>
#include <QWidget>

#include <vector>

#include "cad2dagmc/gui/icons.hpp"

namespace cad2dagmc::gui {

// SolidWorks / Coreform Cubit style tabbed Command Ribbon with grouped
// icon-over-text tool buttons and mutually exclusive Selection Mode controls.
class RibbonBar : public QWidget {
  Q_OBJECT
 public:
  explicit RibbonBar(QWidget* parent = nullptr);

  void refresh_icons(const QColor& icon_color, bool dark_theme);
  void set_busy(bool busy);
  void set_pick_mode(int mode);  // 0=Volume, 1=Surface, 2=Measure

 signals:
  void import_clicked();
  void export_clicked();
  void save_recipe_clicked();
  void export_python_clicked();
  void run_all_clicked();
  void heal_clicked();
  void imprint_clicked();
  void facet_clicked();
  void verify_clicked();
  void preset_clicked(int preset_index);
  void clear_mesh_overrides_clicked();
  void auto_assign_materials_clicked();
  void color_by_clicked(int color_mode);
  void graveyard_toggled(bool on);
  void fit_clicked();
  void render_mode_clicked(int render_mode);
  void standard_view_clicked(float yaw_deg, float pitch_deg);
  void pick_mode_changed(int mode);
  void clear_measure_clicked();
  void theme_toggled();

 private:
  struct IconBinding {
    QToolButton* btn = nullptr;
    IconId id;
    bool always_white = false;
  };

  QWidget* make_group(const QString& title,
                      const std::vector<QToolButton*>& buttons,
                      QWidget* parent);
  QToolButton* make_btn(const QString& label,
                        IconId icon_id,
                        QWidget* parent,
                        bool checkable = false,
                        bool primary = false);

  QTabWidget* tabs_ = nullptr;
  QButtonGroup* pick_group_ = nullptr;
  QToolButton* btn_import_ = nullptr;
  QToolButton* btn_run_ = nullptr;
  QToolButton* btn_verify_ = nullptr;
  QToolButton* btn_export_ = nullptr;
  QToolButton* btn_theme_ = nullptr;
  QToolButton* btn_pick_vol_ = nullptr;
  QToolButton* btn_pick_surf_ = nullptr;
  QToolButton* btn_pick_meas_ = nullptr;
  std::vector<IconBinding> icon_bindings_;
};

}  // namespace cad2dagmc::gui
