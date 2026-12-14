#include "logger.hpp"

#include <iostream>

namespace jq {

Logger& Logger::instance() {
  static Logger inst;
  return inst;
}

void Logger::set_level(LogLevel level) {
  std::lock_guard<std::mutex> lk(m_);
  level_ = level;
}

LogLevel Logger::level() const {
  std::lock_guard<std::mutex> lk(m_);
  return level_;
}

std::optional<LogLevel> Logger::parse_level(std::string_view s) {
  if (s == "debug") return LogLevel::Debug;
  if (s == "info") return LogLevel::Info;
  if (s == "warn") return LogLevel::Warn;
  if (s == "error") return LogLevel::Error;
  if (s == "off") return LogLevel::Off;
  return std::nullopt;
}

void Logger::log(LogLevel level, std::string_view event, json fields) {
  static constexpr const char* kNames[] = {"debug", "info", "warn", "error"};
  std::lock_guard<std::mutex> lk(m_);
  if (level < level_ || level == LogLevel::Off) return;
  json line = json::object();
  line["ts"] = now_ms();
  line["level"] = kNames[static_cast<int>(level)];
  line["event"] = std::string(event);
  if (fields.is_object()) {
    for (auto it = fields.begin(); it != fields.end(); ++it)
      line[it.key()] = std::move(it.value());
  }
  std::cerr << dump_json(line) << '\n';
}

}  // namespace jq
