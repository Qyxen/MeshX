// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QObject>
#include <QString>
#include <QThread>

#include <functional>

#include "cad2dagmc/core/progress.hpp"
#include "cad2dagmc/core/result.hpp"

namespace cad2dagmc::gui {

// Runs a single long-running cad2dagmc operation on a background QThread so the
// GUI stays responsive and supports live progress + CancelToken.
class PipelineWorker : public QThread {
  Q_OBJECT
 public:
  using TaskFn = std::function<Status(ProgressSink, CancelToken)>;

  PipelineWorker(TaskFn task, QObject* parent = nullptr)
      : QThread(parent), task_(std::move(task)) {}

  void request_cancel() { cancel_.cancel(); }

 signals:
  void progress_changed(int percent, const QString& message);
  void finished_status(bool ok, const QString& error_message);

 protected:
  void run() override {
    ProgressSink sink = [this](double frac, std::string_view msg) {
      const int pct = static_cast<int>(frac * 100.0);
      emit progress_changed(pct, QString::fromUtf8(msg.data(), static_cast<int>(msg.size())));
    };
    Status st = task_(sink, cancel_);
    if (st.is_ok()) {
      emit finished_status(true, QString());
    } else {
      emit finished_status(false, QString::fromStdString(st.error().message));
    }
  }

 private:
  TaskFn task_;
  CancelToken cancel_;
};

}  // namespace cad2dagmc::gui
