// SPDX-License-Identifier: BSD-3-Clause
#include "cad2dagmc/core/logger.hpp"

#include <cstdio>

namespace cad2dagmc {

const char* log_level_name(LogLevel level) {
  switch (level) {
    case LogLevel::Debug: return "DEBUG";
    case LogLevel::Info:  return "INFO";
    case LogLevel::Warn:  return "WARN";
    case LogLevel::Error: return "ERROR";
  }
  return "INFO";
}

LogSink stderr_log_sink() {
  return [](LogLevel level, std::string_view message) {
    std::fprintf(stderr, "[%s] %.*s\n",
                 log_level_name(level),
                 static_cast<int>(message.size()),
                 message.data());
  };
}

Logger::Logger(LogSink sink, LogLevel min_level)
    : sink_(std::move(sink)), min_level_(min_level) {}

void Logger::log(LogLevel level, std::string_view message) const {
  if (static_cast<int>(level) < static_cast<int>(min_level_)) {
    return;
  }
  if (sink_) {
    sink_(level, message);
  }
}

}  // namespace cad2dagmc
