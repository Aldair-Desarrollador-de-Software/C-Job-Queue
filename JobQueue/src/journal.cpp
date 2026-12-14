#include "journal.hpp"

#include <algorithm>
#include <map>
#include <system_error>

#include "logger.hpp"

namespace jq {

namespace fs = std::filesystem;

Journal::Journal(fs::path path) : path_(std::move(path)) {
  if (!enabled()) return;
  std::error_code ec;
  if (path_.has_parent_path()) fs::create_directories(path_.parent_path(), ec);
}

void Journal::open_for_append() {
  out_.close();
  out_.clear();
  out_.open(path_, std::ios::app | std::ios::binary);
  if (!out_) throw std::runtime_error("no se puede abrir la bitacora: " + path_.string());
}

std::vector<Job> Journal::load() {
  std::lock_guard<std::mutex> lk(m_);
  std::vector<Job> result;
  if (!enabled()) return result;
  std::ifstream in(path_, std::ios::binary);
  if (!in) return result;  // primera ejecucion

  std::map<std::string, Job> latest;
  std::string line;
  std::size_t bad = 0;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    try {
      const json rec = json::parse(line);
      Job job = job_from_record(rec);
      latest[job.id] = std::move(job);
    } catch (const std::exception&) {
      ++bad;
    }
  }
  if (bad > 0) log_warn("journal.corrupt_lines_skipped", {{"count", bad}});
  for (auto& kv : latest) result.push_back(std::move(kv.second));
  std::sort(result.begin(), result.end(),
            [](const Job& a, const Job& b) { return a.seq < b.seq; });
  return result;
}

void Journal::rewrite(const std::vector<Job>& jobs) {
  std::lock_guard<std::mutex> lk(m_);
  if (!enabled()) return;
  out_.close();
  const fs::path tmp = path_.string() + ".tmp";
  {
    std::ofstream tmp_out(tmp, std::ios::trunc | std::ios::binary);
    if (!tmp_out) throw std::runtime_error("no se puede escribir: " + tmp.string());
    for (const Job& j : jobs) tmp_out << dump_json(to_record_json(j)) << '\n';
    tmp_out.flush();
    if (!tmp_out) throw std::runtime_error("fallo al escribir: " + tmp.string());
  }
  std::error_code ec;
  fs::rename(tmp, path_, ec);
  if (ec) {  // algunas plataformas no reemplazan el destino existente
    fs::remove(path_, ec);
    fs::rename(tmp, path_, ec);
    if (ec) throw std::runtime_error("no se puede reemplazar la bitacora: " + ec.message());
  }
  open_for_append();
}

void Journal::append(const Job& job) noexcept {
  if (!enabled()) return;
  try {
    std::lock_guard<std::mutex> lk(m_);
    if (!out_.is_open()) open_for_append();
    out_ << dump_json(to_record_json(job)) << '\n';
    out_.flush();
    if (!out_ && !write_error_logged_) {
      write_error_logged_ = true;
      log_error("journal.write_failed", {{"path", path_.string()}});
    }
  } catch (const std::exception& e) {
    log_error("journal.append_exception", {{"what", e.what()}});
  }
}

}  // namespace jq
