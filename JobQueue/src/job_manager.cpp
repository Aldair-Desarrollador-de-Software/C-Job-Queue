#include "job_manager.hpp"

#include <algorithm>
#include <cstdio>

#include "errors.hpp"
#include "logger.hpp"

namespace jq {

namespace {
constexpr std::size_t idx(JobStatus s) { return static_cast<std::size_t>(s); }
}  // namespace

JobManager::JobManager(ManagerConfig config,
                       std::shared_ptr<const JobTypeRegistry> registry,
                       std::unique_ptr<Journal> journal)
    : cfg_(std::move(config)),
      registry_(std::move(registry)),
      journal_(journal ? std::move(journal)
                       : std::make_unique<Journal>(std::filesystem::path{})) {
  if (!registry_) throw std::invalid_argument("registry nulo");
  std::random_device rd;
  rng_.seed((static_cast<std::uint64_t>(rd()) << 32) ^ rd());

  std::lock_guard<std::mutex> lk(m_);
  recover_locked(journal_->load());
}

JobManager::~JobManager() { shutdown(); }

// ---------------------------------------------------------------- recuperacion

void JobManager::recover_locked(std::vector<Job> persisted) {
  // Conservar solo el historial mas reciente de trabajos terminados.
  std::size_t finished = 0;
  for (const Job& j : persisted) finished += is_terminal(j.status) ? 1 : 0;
  std::size_t to_drop =
      finished > cfg_.max_finished_retained ? finished - cfg_.max_finished_retained : 0;

  std::size_t requeued = 0, interrupted = 0;
  std::vector<Job> kept;
  for (Job& j : persisted) {
    if (is_terminal(j.status) && to_drop > 0) {
      --to_drop;  // persisted viene ordenado por seq: se descartan los mas viejos
      continue;
    }
    if (j.status == JobStatus::Running) {
      // El proceso cayo a mitad de ejecucion: el intento cuenta como consumido.
      ++interrupted;
      if (j.attempts > cfg_.max_retries) {
        j.status = JobStatus::Failed;
        j.error = "interrumpido por un reinicio y sin intentos restantes";
      } else {
        j.status = JobStatus::Queued;
        j.error = "interrumpido por un reinicio; reencolado";
      }
      j.updated_at_ms = now_ms();
    }
    if (j.status == JobStatus::Queued) ++requeued;
    kept.push_back(std::move(j));
  }

  for (Job& j : kept) {
    const std::uint64_t seq = j.seq;
    next_seq_ = std::max(next_seq_, seq + 1);
    ++counts_[idx(j.status)];
    if (j.status == JobStatus::Queued) ready_.insert({j.priority, seq});
    by_id_[j.id] = seq;
    jobs_.emplace(seq, std::move(j));
  }

  if (journal_->enabled()) {
    std::vector<Job> snapshot;
    snapshot.reserve(jobs_.size());
    for (auto& kv : jobs_) snapshot.push_back(kv.second);
    journal_->rewrite(snapshot);
    if (!jobs_.empty())
      log_info("manager.recovered", {{"jobs", jobs_.size()},
                                      {"queued", requeued},
                                      {"interrupted", interrupted}});
  }
}

// ------------------------------------------------------------------ ciclo de vida

void JobManager::start() {
  std::lock_guard<std::mutex> life(lifecycle_m_);
  {
    std::lock_guard<std::mutex> lk(m_);
    if (stopping_) return;
  }
  if (!threads_.empty()) return;
  threads_.reserve(cfg_.workers);
  for (std::size_t i = 0; i < cfg_.workers; ++i)
    threads_.emplace_back([this] { worker_loop(); });
  log_info("manager.started", {{"workers", cfg_.workers}});
}

void JobManager::shutdown() {
  std::lock_guard<std::mutex> life(lifecycle_m_);
  {
    std::lock_guard<std::mutex> lk(m_);
    if (!stopping_) log_info("manager.stopping");
    stopping_ = true;
  }
  work_cv_.notify_all();
  for (std::thread& t : threads_)
    if (t.joinable()) t.join();
  if (!threads_.empty()) log_info("manager.stopped");
  threads_.clear();
}

// ------------------------------------------------------------------------- API

std::string JobManager::submit(const std::string& type, json payload, int priority) {
  const JobType* jt = registry_->find(type);
  if (!jt) throw ValidationError("tipo de trabajo desconocido: '" + type + "'");
  if (priority < 1 || priority > 5)
    throw ValidationError("'priority' debe estar entre 1 y 5");
  if (!payload.is_object()) throw ValidationError("'payload' debe ser un objeto JSON");
  jt->validate(payload);  // fuera del lock; el registro es inmutable

  std::string id;
  {
    std::lock_guard<std::mutex> lk(m_);
    if (stopping_) throw ShutdownError("el servicio se esta apagando");
    if (counts_[idx(JobStatus::Queued)] >= cfg_.max_queued)
      throw QueueFullError("la cola esta llena");

    Job job;
    do { job.id = new_id_locked(); } while (by_id_.count(job.id) != 0);
    job.type = type;
    job.payload = std::move(payload);
    job.priority = priority;
    job.status = JobStatus::Queued;
    job.created_at_ms = job.updated_at_ms = now_ms();
    job.seq = next_seq_++;
    id = job.id;

    ++counts_[idx(JobStatus::Queued)];
    ready_.insert({job.priority, job.seq});
    by_id_[job.id] = job.seq;
    persist_locked(job);
    jobs_.emplace(job.seq, std::move(job));
  }
  work_cv_.notify_one();
  return id;
}

std::optional<Job> JobManager::get(const std::string& id) const {
  std::lock_guard<std::mutex> lk(m_);
  const auto it = by_id_.find(id);
  if (it == by_id_.end()) return std::nullopt;
  return jobs_.at(it->second);
}

ListResult JobManager::list(std::optional<JobStatus> status, std::size_t limit,
                            std::size_t offset) const {
  ListResult out;
  std::lock_guard<std::mutex> lk(m_);
  out.total = status ? counts_[idx(*status)] : jobs_.size();
  std::size_t skipped = 0;
  // Mas recientes primero.
  for (auto it = jobs_.rbegin(); it != jobs_.rend() && out.items.size() < limit; ++it) {
    if (status && it->second.status != *status) continue;
    if (skipped < offset) { ++skipped; continue; }
    out.items.push_back(it->second);
  }
  return out;
}

CancelOutcome JobManager::cancel(const std::string& id, Job* snapshot) {
  std::lock_guard<std::mutex> lk(m_);
  const auto it = by_id_.find(id);
  if (it == by_id_.end()) return CancelOutcome::NotFound;
  Job& job = jobs_.at(it->second);
  if (job.status != JobStatus::Queued) return CancelOutcome::NotCancellable;

  // Esta en `ready_` o en `delayed_` (esperando reintento).
  if (ready_.erase({job.priority, job.seq}) == 0) {
    for (auto d = delayed_.begin(); d != delayed_.end(); ++d) {
      if (d->second.seq == job.seq) { delayed_.erase(d); break; }
    }
  }
  set_status_locked(job, JobStatus::Cancelled);
  job.next_run_at_ms = 0;
  persist_locked(job);
  if (snapshot) *snapshot = job;
  idle_cv_.notify_all();
  return CancelOutcome::Cancelled;
}

Stats JobManager::stats() const {
  std::lock_guard<std::mutex> lk(m_);
  Stats s;
  s.counts = counts_;
  s.workers = cfg_.workers;
  s.waiting_retry = delayed_.size();
  s.retries_total = retries_total_;
  s.completed_total = completed_total_;
  s.accepting = !stopping_;
  return s;
}

bool JobManager::wait_idle(std::chrono::milliseconds timeout) const {
  std::unique_lock<std::mutex> lk(m_);
  return idle_cv_.wait_for(lk, timeout, [this] {
    return counts_[idx(JobStatus::Queued)] == 0 && counts_[idx(JobStatus::Running)] == 0;
  });
}

// -------------------------------------------------------------------- workers

void JobManager::worker_loop() {
  std::unique_lock<std::mutex> lk(m_);
  for (;;) {
    // Al apagar NO se toman trabajos nuevos; los que ya corren terminan antes
    // de que el hilo regrese a este punto.
    if (stopping_) return;

    promote_due_locked(std::chrono::steady_clock::now());

    if (!ready_.empty()) {
      const ReadyKey key = *ready_.begin();
      ready_.erase(ready_.begin());
      Job& job = jobs_.at(key.seq);
      set_status_locked(job, JobStatus::Running);
      ++job.attempts;
      job.updated_at_ms = now_ms();
      job.next_run_at_ms = 0;
      persist_locked(job);
      const Job snapshot = job;  // copia: el handler corre sin el lock

      lk.unlock();
      Outcome outcome = execute(snapshot);
      lk.lock();

      apply_outcome_locked(key.seq, std::move(outcome));
      idle_cv_.notify_all();
      continue;
    }

    if (delayed_.empty()) {
      work_cv_.wait(lk);
    } else {
      // COPIA del instante: wait_until recibe una referencia y, mientras el hilo
      // duerme sin el lock, otro hilo puede borrar ese nodo de delayed_
      // (promocion o cancelacion). Pasar la referencia al nodo seria un
      // use-after-free (detectado con AddressSanitizer).
      const SteadyTime wake_at = delayed_.begin()->first;
      work_cv_.wait_until(lk, wake_at);
    }
    // El bucle vuelve a evaluar todo: tolera despertares espurios.
  }
}

JobManager::Outcome JobManager::execute(const Job& job) const {
  Outcome out;
  const JobType* type = registry_->find(job.type);
  if (!type) {
    out.kind = Outcome::Kind::Permanent;
    out.error = "tipo de trabajo no registrado: " + job.type;
    return out;
  }
  try {
    out.result = type->run(job.payload, ExecutionContext{job.attempts});
    out.kind = Outcome::Kind::Success;
  } catch (const PermanentError& e) {
    out.kind = Outcome::Kind::Permanent;
    out.error = e.what();
  } catch (const std::exception& e) {
    out.kind = Outcome::Kind::Retryable;
    out.error = e.what();
  } catch (...) {
    out.kind = Outcome::Kind::Retryable;
    out.error = "excepcion desconocida";
  }
  return out;
}

void JobManager::apply_outcome_locked(std::uint64_t seq, Outcome outcome) {
  Job& job = jobs_.at(seq);
  job.updated_at_ms = now_ms();

  switch (outcome.kind) {
    case Outcome::Kind::Success:
      job.result = std::move(outcome.result);
      job.error.clear();
      set_status_locked(job, JobStatus::Done);
      ++completed_total_;
      log_debug("job.done", {{"id", job.id}, {"type", job.type}, {"attempts", job.attempts}});
      break;

    case Outcome::Kind::Permanent:
      job.error = std::move(outcome.error);
      set_status_locked(job, JobStatus::Failed);
      ++completed_total_;
      log_warn("job.failed", {{"id", job.id}, {"type", job.type}, {"error", job.error}});
      break;

    case Outcome::Kind::Retryable:
      job.error = std::move(outcome.error);
      if (job.attempts <= cfg_.max_retries) {
        // espera = base * 2^(reintento-1), con tope
        const int exp = std::min(job.attempts - 1, 20);
        auto delay = cfg_.retry_base * (1LL << exp);
        if (delay > cfg_.retry_max) delay = cfg_.retry_max;
        set_status_locked(job, JobStatus::Queued);
        job.next_run_at_ms = now_ms() + delay.count();
        delayed_.emplace(std::chrono::steady_clock::now() + delay,
                         ReadyKey{job.priority, job.seq});
        ++retries_total_;
        log_info("job.retry_scheduled", {{"id", job.id}, {"attempt", job.attempts},
                                          {"delay_ms", delay.count()}, {"error", job.error}});
        work_cv_.notify_one();  // cambio el primer vencimiento de delayed_
      } else {
        set_status_locked(job, JobStatus::Failed);
        ++completed_total_;
        log_warn("job.failed", {{"id", job.id}, {"type", job.type},
                                 {"attempts", job.attempts}, {"error", job.error}});
      }
      break;
  }
  persist_locked(job);
}

void JobManager::promote_due_locked(SteadyTime now) {
  while (!delayed_.empty() && delayed_.begin()->first <= now) {
    ready_.insert(delayed_.begin()->second);
    delayed_.erase(delayed_.begin());
  }
}

// ------------------------------------------------------------------- helpers

void JobManager::set_status_locked(Job& job, JobStatus s) {
  --counts_[idx(job.status)];
  job.status = s;
  ++counts_[idx(s)];
}

void JobManager::persist_locked(const Job& job) { journal_->append(job); }

std::string JobManager::new_id_locked() {
  // UUID v4 (aleatorio, no criptografico: los ids no son secretos).
  std::uint64_t hi = rng_(), lo = rng_();
  hi = (hi & 0xFFFFFFFFFFFF0FFFULL) | 0x0000000000004000ULL;
  lo = (lo & 0x3FFFFFFFFFFFFFFFULL) | 0x8000000000000000ULL;
  char buf[37];
  std::snprintf(buf, sizeof buf, "%08x-%04x-%04x-%04x-%012llx",
                static_cast<unsigned>(hi >> 32), static_cast<unsigned>((hi >> 16) & 0xFFFF),
                static_cast<unsigned>(hi & 0xFFFF), static_cast<unsigned>(lo >> 48),
                static_cast<unsigned long long>(lo & 0xFFFFFFFFFFFFULL));
  return buf;
}

}  // namespace jq
