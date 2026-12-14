// Capa HTTP: traduce peticiones REST a llamadas de JobManager. No contiene
// logica de negocio.
#pragma once
#include <filesystem>
#include <memory>
#include <string>

#include "job_manager.hpp"

namespace jq {

struct ApiOptions {
  std::string host = "127.0.0.1";
  int port = 8080;  // 0 = puerto libre elegido por el sistema
  std::size_t http_threads = 8;
  std::size_t max_body_bytes = 1 << 20;
  std::filesystem::path web_dir;  // vacio = no servir el panel
};

class ApiServer {
 public:
  ApiServer(JobManager& manager, ApiOptions options);
  ~ApiServer();
  ApiServer(const ApiServer&) = delete;
  ApiServer& operator=(const ApiServer&) = delete;

  // Enlaza el socket; devuelve el puerto real. Lanza std::runtime_error.
  int bind();
  // Bloquea atendiendo peticiones hasta que se llame a stop().
  void serve();
  // Deja de aceptar conexiones y hace regresar a serve(). Thread-safe.
  void stop();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace jq
