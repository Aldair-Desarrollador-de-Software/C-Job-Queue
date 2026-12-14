// Punto de entrada: arma las piezas, atiende HTTP y coordina el apagado ordenado.
#include <atomic>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <iostream>
#include <thread>
#include <vector>

#include "api_server.hpp"
#include "config.hpp"
#include "job_manager.hpp"
#include "job_types.hpp"
#include "logger.hpp"

namespace {

// Un handler de senales solo puede tocar objetos atomicos libres de bloqueo.
std::atomic<int> g_signal{0};
static_assert(std::atomic<int>::is_always_lock_free, "se requiere atomic<int> lock-free");

extern "C" void on_signal(int sig) { g_signal.store(sig, std::memory_order_relaxed); }

namespace fs = std::filesystem;

fs::path find_web_dir(const fs::path& requested, const char* argv0) {
  std::error_code ec;
  if (!requested.empty()) return requested;
  std::vector<fs::path> candidates = {"web"};
  const fs::path exe_dir = fs::absolute(fs::path(argv0), ec).parent_path();
  candidates.push_back(exe_dir / "web");
  candidates.push_back(exe_dir / ".." / "web");
  for (const auto& c : candidates)
    if (fs::is_regular_file(c / "index.html", ec)) return c;
  return {};
}

}  // namespace

int main(int argc, char** argv) {
  using namespace jq;

  const ParseResult parsed = parse_args(argc, argv);
  if (!parsed.config) return parsed.exit_code;
  const Config& cfg = *parsed.config;
  Logger::instance().set_level(cfg.log_level);

  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
#ifdef SIGBREAK
  std::signal(SIGBREAK, on_signal);  // Ctrl+Break en Windows
#endif

  try {
    std::error_code ec;
    fs::create_directories(cfg.data_root, ec);  // raiz de hash_file

    ManagerConfig mc;
    mc.workers = cfg.workers;
    mc.max_retries = cfg.max_retries;
    mc.retry_base = std::chrono::milliseconds(cfg.retry_base_ms);
    mc.max_queued = cfg.max_queued;

    auto registry = std::make_shared<const JobTypeRegistry>(make_default_registry(cfg.data_root));
    JobManager manager(mc, registry, std::make_unique<Journal>(cfg.journal_path));

    ApiOptions ao;
    ao.host = cfg.host;
    ao.port = cfg.port;
    ao.http_threads = cfg.http_threads;
    ao.web_dir = find_web_dir(cfg.web_dir, argv[0]);
    ApiServer server(manager, ao);
    const int port = server.bind();

    manager.start();
    std::thread http_thread([&server] { server.serve(); });

    log_info("service.listening", {{"host", cfg.host}, {"port", port},
                                    {"workers", cfg.workers},
                                    {"persistence", !cfg.journal_path.empty()},
                                    {"web_dir", ao.web_dir.string()}});
    std::cout << "\nJob Queue Service listo en http://" << cfg.host << ':' << port << "/\n"
              << "Pulsa Ctrl+C para apagar de forma ordenada.\n" << std::endl;

    while (g_signal.load(std::memory_order_relaxed) == 0)
      std::this_thread::sleep_for(std::chrono::milliseconds(100));

    log_info("service.signal_received", {{"signal", g_signal.load()}});
    server.stop();       // 1) cierra el socket: no entran peticiones nuevas
    http_thread.join();  //    y espera a las que estaban en curso
    manager.shutdown();  // 2) termina los trabajos en ejecucion y une los hilos
    log_info("service.stopped");
    return 0;
  } catch (const std::exception& e) {
    log_error("service.fatal", {{"what", e.what()}});
    std::cerr << "error fatal: " << e.what() << std::endl;
    return 1;
  }
}
