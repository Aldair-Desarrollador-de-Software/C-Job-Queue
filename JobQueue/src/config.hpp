// Configuracion por linea de comandos.
#pragma once
#include <filesystem>
#include <optional>
#include <string>

#include "logger.hpp"

namespace jq {

struct Config {
  std::string host = "127.0.0.1";
  int port = 8080;
  std::size_t workers = 4;
  std::size_t http_threads = 8;
  int max_retries = 3;
  long long retry_base_ms = 1000;
  std::size_t max_queued = 100000;
  std::filesystem::path journal_path = "data/jobs.journal";  // vacio = en memoria
  std::filesystem::path data_root = "data/files";  // raiz permitida para hash_file
  std::filesystem::path web_dir;  // vacio = autodetectar
  LogLevel log_level = LogLevel::Info;
};

struct ParseResult {
  std::optional<Config> config;  // vacio si hay que terminar (error o --help)
  int exit_code = 0;
};

ParseResult parse_args(int argc, char** argv);
std::string usage_text();

}  // namespace jq
