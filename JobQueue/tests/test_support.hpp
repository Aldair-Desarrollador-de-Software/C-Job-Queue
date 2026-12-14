// Utilidades compartidas por los tests.
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <random>
#include <string>
#include <vector>

#include "job_manager.hpp"
#include "job_types.hpp"

namespace testsupport {

// Directorio temporal que se borra al salir de scope (RAII).
class TempDir {
 public:
  TempDir() {
    std::random_device rd;
    path_ = std::filesystem::temp_directory_path() /
            ("jq_test_" + std::to_string(rd()) + "_" + std::to_string(rd()));
    std::filesystem::create_directories(path_);
  }
  ~TempDir() { std::error_code ec; std::filesystem::remove_all(path_, ec); }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;
  const std::filesystem::path& path() const { return path_; }
 private:
  std::filesystem::path path_;
};

// Puerta: bloquea a los handlers hasta que el test la abre.
class Gate {
 public:
  void wait_open() {
    std::unique_lock<std::mutex> lk(m_);
    cv_.wait(lk, [this] { return open_; });
  }
  void open() {
    { std::lock_guard<std::mutex> lk(m_); open_ = true; }
    cv_.notify_all();
  }
  // Espera a que `n` handlers hayan llegado a la puerta.
  bool wait_arrived(int n, std::chrono::milliseconds timeout = std::chrono::seconds(5)) {
    std::unique_lock<std::mutex> lk(m_);
    return cv_.wait_for(lk, timeout, [&] { return arrived_ >= n; });
  }
  void arrive() {
    { std::lock_guard<std::mutex> lk(m_); ++arrived_; }
    cv_.notify_all();
  }
 private:
  std::mutex m_;
  std::condition_variable cv_;
  bool open_ = false;
  int arrived_ = 0;
};

inline jq::JobType simple_type(const std::string& name,
                               std::function<jq::json(const jq::json&, const jq::ExecutionContext&)> run) {
  jq::JobType t;
  t.name = name;
  t.validate = [](const jq::json&) {};
  t.run = std::move(run);
  return t;
}

inline jq::ManagerConfig fast_config(std::size_t workers) {
  jq::ManagerConfig c;
  c.workers = workers;
  c.retry_base = std::chrono::milliseconds(10);
  return c;
}

}  // namespace testsupport
