// Excepciones de dominio del servicio.
#pragma once
#include <stdexcept>
#include <string>

namespace jq {

// La entrada del cliente no es valida (HTTP 400).
class ValidationError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Un trabajo fallo y reintentar no tiene sentido (p. ej. ruta prohibida).
class PermanentError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// El servicio esta apagandose y no acepta trabajos nuevos (HTTP 503).
class ShutdownError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Se alcanzo el limite de trabajos pendientes (HTTP 429).
class QueueFullError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

}  // namespace jq
