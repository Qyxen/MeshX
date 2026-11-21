// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QAbstractItemModel>
#include <QColor>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QStyledItemDelegate>

#include <cstdint>
#include <map>
#include <set>
#include <vector>

#include "cad2dagmc/api/project.hpp"
#include "cad2dagmc/gui/project_snapshot.hpp"

namespace cad2dagmc::gui {

enum class TreeItemKind : int {
  Volume = 0,
  Surface = 1,
};

// Custom roles used by ProjectTreeModel and ProjectTreeFilterProxy (GUI-3.3).
enum TreeRoles : int {
  KindRole = Qt::UserRole,
  EntityIdRole = Qt::UserRole + 1,
  MaterialOrBcRole = Qt::UserRole + 2,
  HasIssueRole = Qt::UserRole + 3,
  IsHiddenRole = Qt::UserRole + 4,
};

// High-performance 2-level QAbstractItemModel (Volume -> adjacent Surfaces)
// replacing QTreeWidget so 500+ volume models refresh in < 100 ms (GUI-3.3 / A3).
class ProjectTreeModel : public QAbstractItemModel {
  Q_OBJECT
 public:
  explicit ProjectTreeModel(QObject* parent = nullptr);

  void set_snapshot(const ProjectSnapshot& snap,
                    const std::set<std::uint32_t>& hidden_vols,
                    const std::set<std::uint32_t>& issue_ids = {},
                    const std::map<std::string, QColor>& mat_colors = {});
  void set_hidden_volumes(const std::set<std::uint32_t>& hidden_vols);
  void set_material_colors(const std::map<std::string, QColor>& mat_colors);

  QStringList known_materials() const { return known_materials_; }

  QModelIndex index_for_volume(std::uint32_t vol_id) const;
  QModelIndex index_for_surface(std::uint32_t surf_id) const;

  // QAbstractItemModel interface
  QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
  QModelIndex parent(const QModelIndex& child) const override;
  int rowCount(const QModelIndex& parent = {}) const override;
  int columnCount(const QModelIndex& parent = {}) const override;
  QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  Qt::ItemFlags flags(const QModelIndex& index) const override;
  bool setData(const QModelIndex& index, const QVariant& value, int role) override;

 signals:
  void volume_visibility_toggled(std::uint32_t volume_id, bool visible);
  void volume_material_edited(std::uint32_t volume_id, const QString& material);
  void surface_bc_edited(std::uint32_t surface_id, const QString& bc);

 private:
  struct SurfRow {
    api::SurfaceSummary summary;
    bool shared = false;
  };
  struct VolRow {
    api::VolumeSummary summary;
    std::vector<SurfRow> surfaces;
  };

  std::vector<VolRow> rows_;
  std::set<std::uint32_t> hidden_;
  std::set<std::uint32_t> issues_;
  std::map<std::string, QColor> mat_colors_;
  QStringList known_materials_;
};

// Filter proxy supporting text query + pills: 0=All, 1=Unassigned, 2=Issues, 3=Hidden (GUI-3.4).
class ProjectTreeFilterProxy : public QSortFilterProxyModel {
  Q_OBJECT
 public:
  explicit ProjectTreeFilterProxy(QObject* parent = nullptr);

  void set_search_text(const QString& text);
  void set_pill_mode(int mode);
  int pill_mode() const { return pill_mode_; }

 protected:
  bool filterAcceptsRow(int source_row, const QModelIndex& source_parent) const override;

 private:
  QString search_text_;
  int pill_mode_ = 0;
};

// Inline combo delegate for Column 2 (Material on Volume rows, BC on Surface rows — GUI-3.3).
class MaterialComboDelegate : public QStyledItemDelegate {
  Q_OBJECT
 public:
  explicit MaterialComboDelegate(const ProjectTreeModel* source_model,
                                 QObject* parent = nullptr);
  QWidget* createEditor(QWidget* parent,
                        const QStyleOptionViewItem& option,
                        const QModelIndex& index) const override;
  void setEditorData(QWidget* editor, const QModelIndex& index) const override;
  void setModelData(QWidget* editor,
                    QAbstractItemModel* model,
                    const QModelIndex& index) const override;

 private:
  const ProjectTreeModel* source_model_ = nullptr;
};

}  // namespace cad2dagmc::gui
