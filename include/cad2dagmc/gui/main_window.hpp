// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QTreeWidget>

#include "cad2dagmc/api/project.hpp"
#include "cad2dagmc/gui/viewport_widget.hpp"

namespace cad2dagmc::gui {

class MainWindow : public QMainWindow {
  Q_OBJECT
 public:
  explicit MainWindow(QWidget* parent = nullptr);
  void open_cad_file(const QString& path);

 protected:
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dropEvent(QDropEvent* event) override;

 private:
  void setup_menus_and_toolbar();
  void setup_docks();
  void refresh_volume_tree();
  void refresh_viewport();
  void log_message(const QString& text);

  void on_import();
  void on_heal();
  void on_imprint();
  void on_assign_material();
  void on_facet();
  void on_verify();
  void on_export_h5m();
  void on_run_all();

  api::Project project_;
  ViewportWidget* viewport_ = nullptr;
  QTreeWidget* volume_tree_ = nullptr;
  QLineEdit* tree_filter_ = nullptr;
  QPlainTextEdit* log_view_ = nullptr;

  // Pipeline parameter widgets
  QDoubleSpinBox* heal_tol_ = nullptr;
  QDoubleSpinBox* imprint_fuzzy_ = nullptr;
  QComboBox* overlap_policy_ = nullptr;
  QLineEdit* mat_glob_ = nullptr;
  QLineEdit* mat_name_ = nullptr;
  QCheckBox* graveyard_cb_ = nullptr;
  QDoubleSpinBox* deflection_ = nullptr;
  QDoubleSpinBox* angular_deg_ = nullptr;
  QSpinBox* ray_samples_ = nullptr;
};

}  // namespace cad2dagmc::gui
