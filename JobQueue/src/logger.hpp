// Logger estructurado minimo: una linea JSON por evento, thread-safe.
#pragma once
#include <mutex>
#include <string_view>

#include "job.hpp"

namespace jq {

enum class LogLevel { Debug = 0, Info, Warn, Error, Off };

class Logger {
 public:
  static Logger& instance();

  void set_level(LogLevel level);
  LogLevel level() const;
  static std::optional<LogLevel> parse_level(std::string_view s);

  void log(LogLevel level, std::string_view event,
           json fields = json::object());

 private:
  Logger() = default;
  mutable std::mutex m_;
  LogLevel level_ = LogLevel::Info;
};

inline void log_debug(std::string_view e, json f = json::object()) {
  Logger::instance().log(LogLevel::Debug, e, std::move(f));
}
inline void log_info(std::string_view e, json f = json::object()) {
  Logger::instance().log(LogLevel::Info, e, std::move(f));
}
inline void log_warn(std::string_view e, json f = json::object()) {
  Logger::instance().log(LogLevel::Warn, e, std::move(f));
}
inline void log_error(std::string_view e, json f = json::object()) {
  Logger::instance().log(LogLevel::Error, e, std::move(f));
}

}  // namespace jq
