#include "config.hpp"

#include <charconv>
#include <iostream>
#include <sstream>

namespace jq {

std::string usage_text() {
  return
      "Uso: jobqueued [opciones]\n"
      "\n"
      "  --host <ip>            Direccion de escucha            (127.0.0.1)\n"
      "  --port <n>             Puerto HTTP                     (8080)\n"
      "  --workers <n>          Hilos del pool de trabajos      (4)\n"
      "  --http-threads <n>     Hilos para atender HTTP         (8)\n"
      "  --max-retries <n>      Reintentos por trabajo          (3)\n"
      "  --retry-base-ms <n>    Espera base del backoff, ms     (1000)\n"
      "  --max-queued <n>       Maximo de trabajos en cola      (100000)\n"
      "  --journal <ruta>       Archivo de persistencia         (data/jobs.journal)\n"
      "  --no-persistence       Trabajar solo en memoria\n"
      "  --data-root <dir>      Directorio permitido a hash_file (data/files)\n"
      "  --web-dir <dir>        Carpeta del panel web           (autodetecta)\n"
      "  --log-level <nivel>    debug|info|warn|error|off       (info)\n"
      "  -h, --help             Muestra esta ayuda\n";
}

namespace {

bool to_ll(const std::string& s, long long lo, long long hi, long long& out) {
  const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
  return ec == std::errc() && p == s.data() + s.size() && out >= lo && out <= hi;
}

}  // namespace

ParseResult parse_args(int argc, char** argv) {
  Config cfg;
  auto fail = [](const std::string& msg) {
    std::cerr << "error: " << msg << "\n\n" << usage_text();
    return ParseResult{std::nullopt, 2};
  };

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto value = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
    auto number = [&](long long lo, long long hi, long long& out) {
      const char* v = value();
      return v != nullptr && to_ll(v, lo, hi, out);
    };
    long long n = 0;

    if (arg == "-h" || arg == "--help") {
      std::cout << usage_text();
      return {std::nullopt, 0};
    } else if (arg == "--host") {
      const char* v = value();
      if (!v) return fail("--host requiere un valor");
      cfg.host = v;
    } else if (arg == "--port") {
      if (!number(0, 65535, n)) return fail("--port debe estar entre 0 y 65535");
      cfg.port = static_cast<int>(n);
    } else if (arg == "--workers") {
      if (!number(1, 256, n)) return fail("--workers debe estar entre 1 y 256");
      cfg.workers = static_cast<std::size_t>(n);
    } else if (arg == "--http-threads") {
      if (!number(1, 256, n)) return fail("--http-threads debe estar entre 1 y 256");
      cfg.http_threads = static_cast<std::size_t>(n);
    } else if (arg == "--max-retries") {
      if (!number(0, 10, n)) return fail("--max-retries debe estar entre 0 y 10");
      cfg.max_retries = static_cast<int>(n);
    } else if (arg == "--retry-base-ms") {
      if (!number(1, 600000, n)) return fail("--retry-base-ms debe estar entre 1 y 600000");
      cfg.retry_base_ms = n;
    } else if (arg == "--max-queued") {
      if (!number(1, 100000000, n)) return fail("--max-queued fuera de rango");
      cfg.max_queued = static_cast<std::size_t>(n);
    } else if (arg == "--journal") {
      const char* v = value();
      if (!v) return fail("--journal requiere una ruta");
      cfg.journal_path = v;
    } else if (arg == "--no-persistence") {
      cfg.journal_path.clear();
    } else if (arg == "--data-root") {
      const char* v = value();
      if (!v) return fail("--data-root requiere una ruta");
      cfg.data_root = v;
    } else if (arg == "--web-dir") {
      const char* v = value();
      if (!v) return fail("--web-dir requiere una ruta");
      cfg.web_dir = v;
    } else if (arg == "--log-level") {
      const char* v = value();
      const auto lvl = v ? Logger::parse_level(v) : std::nullopt;
      if (!lvl) return fail("--log-level debe ser debug, info, warn, error u off");
      cfg.log_level = *lvl;
    } else {
      return fail("opcion desconocida: " + arg);
    }
  }
  return {cfg, 0};
}

}  // namespace jq
