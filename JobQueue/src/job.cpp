#include "job.hpp"

#include <chrono>

namespace jq {

namespace {
constexpr const char* kNames[kStatusCount] = {"queued", "running", "done",
                                              "failed", "cancelled"};
}

const char* to_string(JobStatus s) noexcept {
  return kNames[static_cast<std::size_t>(s)];
}

std::optional<JobStatus> parse_status(std::string_view s) noexcept {
  for (std::size_t i = 0; i < kStatusCount; ++i) {
    if (s == kNames[i]) return static_cast<JobStatus>(i);
  }
  return std::nullopt;
}

bool is_terminal(JobStatus s) noexcept {
  return s == JobStatus::Done || s == JobStatus::Failed ||
         s == JobStatus::Cancelled;
}

std::int64_t now_ms() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch())
      .count();
}

json to_api_json(const Job& job) {
  return json{{"id", job.id},
              {"type", job.type},
              {"payload", job.payload},
              {"priority", job.priority},
              {"status", to_string(job.status)},
              {"attempts", job.attempts},
              {"error", job.error.empty() ? json(nullptr) : json(job.error)},
              {"result", job.result},
              {"created_at", job.created_at_ms},
              {"updated_at", job.updated_at_ms},
              {"next_run_at", job.next_run_at_ms}};
}

json to_record_json(const Job& job) {
  json j = to_api_json(job);
  j["seq"] = job.seq;
  return j;
}

Job job_from_record(const json& r) {
  Job j;
  j.id = r.at("id").get<std::string>();
  j.type = r.at("type").get<std::string>();
  j.payload = r.at("payload");
  j.priority = r.at("priority").get<int>();
  const auto st = parse_status(r.at("status").get<std::string>());
  if (!st) throw std::runtime_error("estado desconocido en el registro");
  j.status = *st;
  j.attempts = r.at("attempts").get<int>();
  if (r.contains("error") && r["error"].is_string())
    j.error = r["error"].get<std::string>();
  if (r.contains("result")) j.result = r["result"];
  j.created_at_ms = r.at("created_at").get<std::int64_t>();
  j.updated_at_ms = r.at("updated_at").get<std::int64_t>();
  j.next_run_at_ms = r.value("next_run_at", std::int64_t{0});
  j.seq = r.at("seq").get<std::uint64_t>();
  if (j.id.empty() || j.priority < 1 || j.priority > 5)
    throw std::runtime_error("registro con valores fuera de rango");
  return j;
}

std::string dump_json(const json& j, int indent) {
  return j.dump(indent, ' ', false, json::error_handler_t::replace);
}

}  // namespace jq
