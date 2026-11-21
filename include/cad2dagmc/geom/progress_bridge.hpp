// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <Message_ProgressIndicator.hxx>

#include <string>

#include "cad2dagmc/core/progress.hpp"

namespace cad2dagmc::geom {

// Bridges cad2dagmc::ProgressSink and CancelToken to OCCT's Message_ProgressRange.
class OcctProgressBridge : public Message_ProgressIndicator {
 public:
  OcctProgressBridge(ProgressSink sink, CancelToken cancel)
      : sink_(std::move(sink)), cancel_(std::move(cancel)) {}

  void Show(const Message_ProgressScope& scope,
            const Standard_Boolean is_force) override {
    if (!sink_) {
      return;
    }
    const double pos = GetPosition();
    if (!is_force && std::abs(pos - last_pos_) < 0.01) {
      return;
    }
    last_pos_ = pos;
    const char* name = scope.Name();
    sink_(pos, name ? std::string_view(name) : std::string_view("OCCT"));
  }

  Standard_Boolean UserBreak() override {
    return cancel_.is_cancelled() ? Standard_True : Standard_False;
  }

 private:
  ProgressSink sink_;
  CancelToken cancel_;
  double last_pos_ = -1.0;
};

}  // namespace cad2dagmc::geom
