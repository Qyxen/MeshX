// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QMainWindow>
#include <QProgressBar>
#include <QSpinBox>
#include <QStringList>
#include <QToolButton>
#include <QTreeWidget>

#include <functional>
#include <set>

#include "cad2dagmc/api/project.hpp"
#include "cad2dagmc/gui/command_dock.hpp"
#include "cad2dagmc/gui/local_mesh_panel.hpp"
#include "cad2dagmc/gui/materials_panel.hpp"
#include "cad2dagmc/gui/pipeline_worker.hpp"
#include "cad2dagmc/gui/properties_panel.hpp"
#include "cad2dagmc/gui/theme.hpp"
#include "cad2dagmc/gui/viewport_widget.hpp"

namespace cad2dagmc::gui {

class MainWindow : public QMainWindow {
  Q_OBJECT
 public:
  explicit MainWindow(QWidget* parent = nullptr);
  ~MainWindow() override;

  void open_cad_file(const QString& path);
  void execute_command(const QString& raw, bool from_console = true);
  void enqueue_commands(const QStringList& commands);

 protected:
  void closeEvent(QCloseEvent* event) override;
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dropEvent(QDropEvent* event) override;

 private:
  void setup_menus_and_toolbar();
  void setup_docks();
  void setup_status_bar();
  void apply_theme(ThemeMode mode);
  void refresh_icons();
  void refresh_volume_tree();
  void refresh_viewport();
  void sync_selection_to_tree(const std::set<std::uint32_t>& selected);
  void sync_visibility_to_tree(const std::set<std::uint32_t>& hidden);
  void update_properties_panel(const std::set<std::uint32_t>& selected);
  void set_busy(bool busy, const QString& label = QString());
  void run_async_task(const QString& label,
                      PipelineWorker::TaskFn task,
                      std::function<void(bool, const QString&)> on_done);
  void run_next_queued_command();

  void on_import();
  void on_heal();
  void on_imprint();
  void on_assign_material();
  void on_facet();
  void on_verify();
  void on_export_h5m();
  void on_save_recipe();
  void on_export_python();
  void on_run_all();
  void on_toggle_theme();

  api::Project project_;
  QString last_import_path_;
  ThemeMode theme_ = ThemeMode::Light;
  PipelineWorker* worker_ = nullptr;
  QStringList pending_commands_;

  ViewportWidget* viewport_ = nullptr;
  QTreeWidget* volume_tree_ = nullptr;
  QLineEdit* tree_filter_ = nullptr;
  MaterialsPanel* materials_panel_ = nullptr;
  PropertiesPanel* props_panel_ = nullptr;
  CommandDockWidget* command_dock_ = nullptr;
  QProgressBar* progress_bar_ = nullptr;
  QToolButton* cancel_btn_ = nullptr;

  // Toolbar actions (kept for theme icon recoloring & busy-state toggle)
  QAction* act_import_ = nullptr;
  QAction* act_run_ = nullptr;
  QAction* act_verify_ = nullptr;
  QAction* act_export_ = nullptr;
  QAction* act_fit_ = nullptr;
  QAction* act_wire_ = nullptr;
  QAction* act_xray_ = nullptr;
  QAction* act_theme_ = nullptr;

  // Pipeline parameter widgets
  QDoubleSpinBox* heal_tol_ = nullptr;
  QDoubleSpinBox* imprint_fuzzy_ = nullptr;
  QComboBox* overlap_policy_ = nullptr;
  QLineEdit* mat_glob_ = nullptr;
  QLineEdit* mat_name_ = nullptr;
  QCheckBox* graveyard_cb_ = nullptr;
  QDoubleSpinBox* deflection_ = nullptr;
  QDoubleSpinBox* angular_deg_ = nullptr;
  QDoubleSpinBox* min_mesh_size_ = nullptr;
  QDoubleSpinBox* max_mesh_size_ = nullptr;
  LocalMeshPanel* local_mesh_panel_ = nullptr;
  QSpinBox* ray_samples_ = nullptr;
};

}  // namespace cad2dagmc::gui
