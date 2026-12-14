// Corazon del servicio: cola con prioridad, pool de hilos, reintentos con
// espera exponencial y persistencia.
//
// Modelo de sincronizacion: UN mutex (m_) protege todo el estado (trabajos,
// colas, contadores). Los handlers de trabajo se ejecutan SIEMPRE fuera del
// mutex, asi que el tiempo bajo el lock es O(log n) y nunca depende del
// trabajo del usuario. Orden de locks: m_ -> Journal::m_ (nunca al reves).
#pragma once
#include <array>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <thread>
#include <unordered_map>
#include <vector>

#include "job.hpp"
#include "job_types.hpp"
#include "journal.hpp"

namespace jq {

struct ManagerConfig {
  std::size_t workers = 4;
  int max_retries = 3;  // reintentos tras el primer intento (total = 1 + 3)
  std::chrono::milliseconds retry_base{1000};   // espera = base * 2^(n-1)
  std::chrono::milliseconds retry_max{60000};   // tope de la espera
  std::size_t max_queued = 100000;              // contrapresion
  std::size_t max_finished_retained = 10000;    // historial conservado al arrancar
};

enum class CancelOutcome { Cancelled, NotFound, NotCancellable };

struct ListResult {
  std::vector<Job> items;
  std::size_t total = 0;  // coincidencias con el filtro (sin paginar)
};

struct Stats {
  std::array<std::size_t, kStatusCount> counts{};
  std::size_t workers = 0;
  std::size_t waiting_retry = 0;  // en cola pero esperando su backoff
  std::uint64_t retries_total = 0;
  std::uint64_t completed_total = 0;
  bool accepting = true;
};

class JobManager {
 public:
  JobManager(ManagerConfig config, std::shared_ptr<const JobTypeRegistry> registry,
             std::unique_ptr<Journal> journal);
  ~JobManager();

  JobManager(const JobManager&) = delete;
  JobManager& operator=(const JobManager&) = delete;

  // Lanza los hilos del pool. Idempotente.
  void start();
  // Deja de aceptar trabajos, espera a los que estan en ejecucion y une los
  // hilos. Los trabajos en cola quedan persistidos para el siguiente arranque.
  // Idempotente.
  void shutdown();

  // Lanza ValidationError, QueueFullError o ShutdownError.
  std::string submit(const std::string& type, json payload, int priority);

  std::optional<Job> get(const std::string& id) const;
  ListResult list(std::optional<JobStatus> status, std::size_t limit,
                  std::size_t offset) const;
  CancelOutcome cancel(const std::string& id, Job* snapshot = nullptr);
  Stats stats() const;

  // Espera a que no haya trabajos en cola ni en ejecucion. Para tests y apagado.
  bool wait_idle(std::chrono::milliseconds timeout) const;

  const ManagerConfig& config() const noexcept { return cfg_; }

 private:
  using SteadyTime = std::chrono::steady_clock::time_point;

  // Orden de despacho: mayor prioridad primero; a igual prioridad, menor seq.
  struct ReadyKey {
    int priority;
    std::uint64_t seq;
    bool operator<(const ReadyKey& o) const {
      if (priority != o.priority) return priority > o.priority;
      return seq < o.seq;
    }
  };

  struct Outcome {
    enum class Kind { Success, Retryable, Permanent } kind = Kind::Success;
    json result = nullptr;
    std::string error;
  };

  void recover_locked(std::vector<Job> persisted);
  void worker_loop();
  Outcome execute(const Job& snapshot) const;
  void apply_outcome_locked(std::uint64_t seq, Outcome outcome);
  void promote_due_locked(SteadyTime now);
  void set_status_locked(Job& job, JobStatus s);
  void persist_locked(const Job& job);
  std::string new_id_locked();

  const ManagerConfig cfg_;
  const std::shared_ptr<const JobTypeRegistry> registry_;
  const std::unique_ptr<Journal> journal_;

  mutable std::mutex m_;
  std::condition_variable work_cv_;
  mutable std::condition_variable idle_cv_;

  // --- Estado protegido por m_ ---
  std::map<std::uint64_t, Job> jobs_;                      // por seq (ordenado)
  std::unordered_map<std::string, std::uint64_t> by_id_;   // id -> seq
  std::set<ReadyKey> ready_;                               // listos para correr
  std::multimap<SteadyTime, ReadyKey> delayed_;            // esperando backoff
  std::array<std::size_t, kStatusCount> counts_{};
  std::uint64_t next_seq_ = 1;
  std::uint64_t retries_total_ = 0;
  std::uint64_t completed_total_ = 0;
  bool stopping_ = false;
  std::mt19937_64 rng_;
  // --------------------------------

  std::mutex lifecycle_m_;  // serializa start()/shutdown()
  std::vector<std::thread> threads_;
};

}  // namespace jq
