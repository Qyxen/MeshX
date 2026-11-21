// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/gui/ui_components.hpp"

#include <QHBoxLayout>
#include <QStyle>

#include <cstring>

#include "cad2dagmc/gui/design_tokens.hpp"

namespace cad2dagmc::gui {

Badge::Badge(const QString& text, const char* role, QWidget* parent)
    : QLabel(text, parent) {
  set_status(text, role);
}

void Badge::set_status(const QString& text, const char* role) {
  QString prefix;
  if (std::strcmp(role, "pass") == 0) prefix = "✓ ";
  else if (std::strcmp(role, "warn") == 0) prefix = "⚠ ";
  else if (std::strcmp(role, "error") == 0) prefix = "✕ ";
  else if (std::strcmp(role, "info") == 0) prefix = "● ";
  const QString full = (!prefix.isEmpty() && !text.startsWith(prefix.trimmed())) ? (prefix + text) : text;
  setText(full);
  setProperty("role", role);
  style()->unpolish(this);
  style()->polish(this);
}

SegmentedControl::SegmentedControl(const QStringList& labels, QWidget* parent)
    : QFrame(parent) {
  auto* lay = new QHBoxLayout(this);
  lay->setContentsMargins(0, 0, 0, 0);
  lay->setSpacing(2);
  group_ = new QButtonGroup(this);
  group_->setExclusive(true);

  for (int i = 0; i < labels.size(); ++i) {
    auto* btn = new QToolButton(this);
    btn->setText(labels[i]);
    btn->setCheckable(true);
    btn->setChecked(i == 0);
    btn->setFixedHeight(24);
    group_->addButton(btn, i);
    lay->addWidget(btn);
  }
  connect(group_, &QButtonGroup::idClicked, this,
          &SegmentedControl::current_index_changed);
}

void SegmentedControl::set_current_index(int index) {
  if (auto* b = group_->button(index)) {
    group_->blockSignals(true);
    b->setChecked(true);
    group_->blockSignals(false);
  }
}

int SegmentedControl::current_index() const {
  return group_->checkedId();
}

DockTitleBar::DockTitleBar(const QString& title, QDockWidget* dock)
    : QFrame(dock) {
  setObjectName("DockTitleBar");
  auto* lay = new QHBoxLayout(this);
  lay->setContentsMargins(8, 3, 6, 3);
  lay->setSpacing(4);

  auto* lbl = new QLabel(title, this);
  lbl->setProperty("role", "group");
  lay->addWidget(lbl);
  lay->addStretch();

  auto* btn_hide = new QToolButton(this);
  btn_hide->setText("×");
  btn_hide->setToolTip(tr("Hide panel"));
  btn_hide->setAccessibleName(tr("Hide panel"));
  btn_hide->setFixedSize(20, 20);
  connect(btn_hide, &QToolButton::clicked, dock, &QDockWidget::close);
  lay->addWidget(btn_hide);
}

Toast::Toast(QWidget* parent) : QFrame(parent) {
  setObjectName("ToastBanner");
  setVisible(false);
  auto* lay = new QHBoxLayout(this);
  lay->setContentsMargins(12, 7, 12, 7);
  label_ = new QLabel(this);
  lay->addWidget(label_);
  timer_ = new QTimer(this);
  timer_->setSingleShot(true);
  connect(timer_, &QTimer::timeout, this, &QWidget::hide);
}

void Toast::show_message(const QString& text, bool is_error, int timeout_ms) {
  QString msg = is_error ? ("✕  " + text) : ("✓  " + text);
  if (parentWidget()) {
    const int max_text_w = std::max(140, parentWidget()->width() - 60);
    msg = label_->fontMetrics().elidedText(msg, Qt::ElideMiddle, max_text_w);
  }
  label_->setText(msg);
  label_->setProperty("role", is_error ? "error" : "pass");
  label_->style()->unpolish(label_);
  label_->style()->polish(label_);
  adjustSize();
  if (parentWidget()) {
    move(std::max(12, parentWidget()->width() - width() - 16),
         std::max(54, parentWidget()->height() - height() - 48));
    raise();
  }
  show();
  timer_->start(timeout_ms);
}

}  // namespace cad2dagmc::gui
