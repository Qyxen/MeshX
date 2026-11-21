// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string_view>

namespace cad2dagmc {

// Thread-safe cancellation token shared between caller and worker.
class CancelToken {
 public:
  CancelToken() : flag_(std::make_shared<std::atomic<bool>>(false)) {}

  void cancel() const { flag_->store(true, std::memory_order_relaxed); }
  bool is_cancelled() const { return flag_->load(std::memory_order_relaxed); }

 private:
  std::shared_ptr<std::atomic<bool>> flag_;
};

// Progress callback: fraction in [0.0, 1.0] and a short status message.
using ProgressSink = std::function<void(double fraction, std::string_view message)>;

inline void report_progress(const ProgressSink& sink,
                            double fraction,
                            std::string_view message) {
  if (sink) {
    sink(fraction, message);
  }
}

}  // namespace cad2dagmc
