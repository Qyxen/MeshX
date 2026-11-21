// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QFrame>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

namespace cad2dagmc::gui {

// Modern collapsible pipeline step card with numbered badge & smooth toggle.
class CollapsibleCard : public QFrame {
  Q_OBJECT
 public:
  CollapsibleCard(const QString& step_num,
                  const QString& title,
                  bool expanded = true,
                  QWidget* parent = nullptr)
      : QFrame(parent) {
    setObjectName("StepCard");
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    header_ = new QToolButton(this);
    header_->setObjectName("StepCardHeader");
    header_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    header_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    header_->setCheckable(true);
    header_->setChecked(expanded);
    step_label_ = step_num + "   " + title;
    update_header_text(expanded);

    body_ = new QWidget(this);
    body_->setObjectName("StepCardBody");
    body_->setVisible(expanded);
    body_layout_ = new QVBoxLayout(body_);
    body_layout_->setContentsMargins(10, 8, 10, 10);
    body_layout_->setSpacing(6);

    outer->addWidget(header_);
    outer->addWidget(body_);

    connect(header_, &QToolButton::toggled, this, [this](bool on) {
      body_->setVisible(on);
      update_header_text(on);
    });
  }

  QVBoxLayout* body_layout() const { return body_layout_; }
  QWidget* body_widget() const { return body_; }

 private:
  void update_header_text(bool expanded) {
    header_->setText((expanded ? "▾  " : "▸  ") + step_label_);
  }

  QString step_label_;
  QToolButton* header_ = nullptr;
  QWidget* body_ = nullptr;
  QVBoxLayout* body_layout_ = nullptr;
};

}  // namespace cad2dagmc::gui
