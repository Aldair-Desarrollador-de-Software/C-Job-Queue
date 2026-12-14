// Persistencia: bitacora append-only con un registro JSON por linea.
// Cada transicion de estado agrega el snapshot completo del trabajo; al leer,
// gana el ultimo registro de cada id. Al arrancar se compacta de forma atomica.
#pragma once
#include <filesystem>
#include <fstream>
#include <mutex>
#include <vector>

#include "job.hpp"

namespace jq {

class Journal {
 public:
  // Ruta vacia = sin persistencia (solo memoria).
  explicit Journal(std::filesystem::path path);

  bool enabled() const noexcept { return !path_.empty(); }

  // Lee la bitacora, ignorando lineas corruptas (p. ej. escritura truncada por
  // un corte). Devuelve los trabajos ordenados por seq.
  std::vector<Job> load();

  // Reemplaza la bitacora por exactamente `jobs` (escritura atomica) y la deja
  // abierta para anexar.
  void rewrite(const std::vector<Job>& jobs);

  // Anexa un snapshot. No lanza: si falla, lo registra en el log.
  void append(const Job& job) noexcept;

 private:
  void open_for_append();

  std::filesystem::path path_;
  std::ofstream out_;
  std::mutex m_;
  bool write_error_logged_ = false;
};

}  // namespace jq
