// Modelo de dominio: un trabajo y sus estados.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace jq {

using json = nlohmann::json;

enum class JobStatus { Queued = 0, Running, Done, Failed, Cancelled };
inline constexpr std::size_t kStatusCount = 5;

const char* to_string(JobStatus s) noexcept;
std::optional<JobStatus> parse_status(std::string_view s) noexcept;
bool is_terminal(JobStatus s) noexcept;

struct Job {
  std::string id;
  std::string type;
  json payload = json::object();
  int priority = 3;  // 1 (baja) .. 5 (alta)
  JobStatus status = JobStatus::Queued;
  int attempts = 0;  // ejecuciones iniciadas
  std::string error;  // ultimo error, si lo hubo
  json result = nullptr;
  std::int64_t created_at_ms = 0;  // epoch, ms
  std::int64_t updated_at_ms = 0;
  std::int64_t next_run_at_ms = 0;  // informativo: proximo reintento
  std::uint64_t seq = 0;  // orden de llegada (FIFO), unico y creciente
};

std::int64_t now_ms();

// Representacion publica (API REST).
json to_api_json(const Job& job);
// Representacion completa para persistencia (incluye seq).
json to_record_json(const Job& job);
// Inversa de to_record_json. Lanza std::exception si el registro es invalido.
Job job_from_record(const json& record);

// dump() seguro: nunca lanza por UTF-8 invalido.
std::string dump_json(const json& j, int indent = -1);

}  // namespace jq
