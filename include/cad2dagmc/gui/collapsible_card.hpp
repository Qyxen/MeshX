// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include "cad2dagmc/gui/pipeline_state.hpp"
#include "cad2dagmc/gui/ui_components.hpp"

namespace cad2dagmc::gui {

// Collapsible pipeline step card with status Badge, timing/summary sub-header,
// Run button, and "Run From Here" action (GUI-3.1).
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

    auto* hdr_row = new QFrame(this);
    auto* hdr_lay = new QHBoxLayout(hdr_row);
    hdr_lay->setContentsMargins(6, 4, 8, 4);
    hdr_lay->setSpacing(6);

    header_ = new QToolButton(hdr_row);
    header_->setObjectName("StepCardHeader");
    header_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    header_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    header_->setCheckable(true);
    header_->setChecked(expanded);
    step_label_ = step_num + "   " + title;
    update_header_text(expanded);

    badge_ = new Badge("Blocked", "muted", hdr_row);
    hdr_lay->addWidget(header_, 1);
    hdr_lay->addWidget(badge_);

    summary_lbl_ = new QLabel(this);
    summary_lbl_->setProperty("role", "muted");
    summary_lbl_->setContentsMargins(12, 0, 10, 4);
    summary_lbl_->setVisible(false);

    body_ = new QWidget(this);
    body_->setObjectName("StepCardBody");
    body_->setVisible(expanded);
    body_layout_ = new QVBoxLayout(body_);
    body_layout_->setContentsMargins(10, 6, 10, 10);
    body_layout_->setSpacing(6);

    outer->addWidget(hdr_row);
    outer->addWidget(summary_lbl_);
    outer->addWidget(body_);

    connect(header_, &QToolButton::toggled, this, [this](bool on) {
      body_->setVisible(on);
      update_header_text(on);
    });
  }

  void set_expanded(bool expanded) { header_->setChecked(expanded); }
  bool is_expanded() const { return header_->isChecked(); }

  void set_step_state(const StepState& st) {
    badge_->set_status(QString::fromLatin1(step_status_label(st.status, st.is_preview)),
                       step_status_role(st.status, st.is_preview));
    if (st.summary.empty() && st.seconds <= 0.0) {
      summary_lbl_->setVisible(false);
    } else {
      QString text = QString::fromStdString(st.summary);
      if (st.seconds > 0.001) {
        text += QString("  (%1 s)").arg(st.seconds, 0, 'f', 2);
      }
      summary_lbl_->setText(text);
      summary_lbl_->setVisible(true);
    }
  }

  QVBoxLayout* body_layout() const { return body_layout_; }
  QWidget* body_widget() const { return body_; }
  Badge* badge() const { return badge_; }

 private:
  void update_header_text(bool expanded) {
    header_->setText((expanded ? "▾  " : "▸  ") + step_label_);
  }

  QString step_label_;
  QToolButton* header_ = nullptr;
  Badge* badge_ = nullptr;
  QLabel* summary_lbl_ = nullptr;
  QWidget* body_ = nullptr;
  QVBoxLayout* body_layout_ = nullptr;
};

}  // namespace cad2dagmc::gui
