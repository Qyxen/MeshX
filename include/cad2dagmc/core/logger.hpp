// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <string_view>

namespace cad2dagmc {

enum class LogLevel {
  Debug = 0,
  Info = 1,
  Warn = 2,
  Error = 3,
};

using LogSink = std::function<void(LogLevel, std::string_view)>;

const char* log_level_name(LogLevel level);
LogSink stderr_log_sink();

// Explicit, non-global logger passed to operations.
class Logger {
 public:
  explicit Logger(LogSink sink = stderr_log_sink(),
                  LogLevel min_level = LogLevel::Info);

  void set_level(LogLevel level) { min_level_ = level; }
  LogLevel level() const { return min_level_; }

  void log(LogLevel level, std::string_view message) const;
  void debug(std::string_view msg) const { log(LogLevel::Debug, msg); }
  void info(std::string_view msg) const { log(LogLevel::Info, msg); }
  void warn(std::string_view msg) const { log(LogLevel::Warn, msg); }
  void error(std::string_view msg) const { log(LogLevel::Error, msg); }

 private:
  LogSink sink_;
  LogLevel min_level_;
};

}  // namespace cad2dagmc
