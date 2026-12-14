// Registro de tipos de trabajo. Cada tipo define como se valida y como se
// ejecuta su payload. El registro es inmutable una vez compartido entre hilos,
// por lo que sus lecturas no requieren sincronizacion.
#pragma once
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "errors.hpp"
#include "job.hpp"

namespace jq {

struct ExecutionContext {
  int attempt = 1;  // 1 = primera ejecucion
};

struct JobType {
  std::string name;
  // Lanza ValidationError si el payload no es aceptable.
  std::function<void(const json& payload)> validate;
  // Devuelve el resultado. Lanza std::exception para fallo reintentable o
  // PermanentError para fallo definitivo.
  std::function<json(const json& payload, const ExecutionContext&)> run;
};

class JobTypeRegistry {
 public:
  void add(JobType type);
  const JobType* find(const std::string& name) const;
  std::vector<std::string> names() const;

 private:
  std::map<std::string, JobType> types_;
};

// Tipos incluidos: sleep, hash_file, flaky.
// `data_root` limita las rutas que puede leer hash_file.
JobTypeRegistry make_default_registry(const std::filesystem::path& data_root);

// Resuelve `candidate` dentro de `root`; lanza ValidationError si escapa.
std::filesystem::path resolve_in_root(const std::filesystem::path& root,
                                      const std::filesystem::path& candidate);

}  // namespace jq
