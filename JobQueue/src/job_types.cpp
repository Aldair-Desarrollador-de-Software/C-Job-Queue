#include "job_types.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <thread>

#include "sha256.hpp"

namespace jq {

void JobTypeRegistry::add(JobType type) {
  const std::string name = type.name;
  types_[name] = std::move(type);
}

const JobType* JobTypeRegistry::find(const std::string& name) const {
  const auto it = types_.find(name);
  return it == types_.end() ? nullptr : &it->second;
}

std::vector<std::string> JobTypeRegistry::names() const {
  std::vector<std::string> out;
  for (const auto& kv : types_) out.push_back(kv.first);
  return out;
}

namespace {

namespace fs = std::filesystem;

std::string comparable(const fs::path& p) {
  std::string s = p.generic_string();
#ifdef _WIN32
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
#endif
  return s;
}

// Entero dentro de [lo, hi] en payload[key]; si falta usa `def` (si hay).
int get_int(const json& payload, const char* key, int lo, int hi,
            std::optional<int> def) {
  if (!payload.contains(key)) {
    if (def) return *def;
    throw ValidationError(std::string("falta el campo '") + key + "'");
  }
  const json& v = payload[key];
  if (!v.is_number_integer())
    throw ValidationError(std::string("'") + key + "' debe ser un entero");
  const double d = v.get<double>();
  if (d < lo || d > hi)
    throw ValidationError(std::string("'") + key + "' debe estar entre " +
                          std::to_string(lo) + " y " + std::to_string(hi));
  return static_cast<int>(d);
}

JobType make_sleep() {
  JobType t;
  t.name = "sleep";
  t.validate = [](const json& p) { get_int(p, "ms", 0, 60000, std::nullopt); };
  t.run = [](const json& p, const ExecutionContext&) {
    const int ms = get_int(p, "ms", 0, 60000, std::nullopt);
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    return json{{"slept_ms", ms}};
  };
  return t;
}

JobType make_flaky() {
  JobType t;
  t.name = "flaky";
  t.validate = [](const json& p) { get_int(p, "fail_times", 0, 10, 1); };
  t.run = [](const json& p, const ExecutionContext& ctx) {
    const int fail_times = get_int(p, "fail_times", 0, 10, 1);
    if (ctx.attempt <= fail_times)
      throw std::runtime_error("fallo simulado en el intento " +
                               std::to_string(ctx.attempt));
    return json{{"succeeded_on_attempt", ctx.attempt}};
  };
  return t;
}

JobType make_hash_file(fs::path root) {
  JobType t;
  t.name = "hash_file";
  t.validate = [root](const json& p) {
    const bool has_path = p.contains("path");
    const bool has_text = p.contains("text");
    if (has_path == has_text)
      throw ValidationError("indica exactamente uno de 'path' o 'text'");
    if (has_path) {
      if (!p["path"].is_string() || p["path"].get<std::string>().empty())
        throw ValidationError("'path' debe ser una cadena no vacia");
      resolve_in_root(root, fs::u8path(p["path"].get<std::string>()));
    } else if (!p["text"].is_string()) {
      throw ValidationError("'text' debe ser una cadena");
    }
  };
  t.run = [root](const json& p, const ExecutionContext&) {
    if (p.contains("text")) {
      const auto text = p["text"].get<std::string>();
      return json{{"algorithm", "sha256"}, {"sha256", sha256_hex(text)},
                  {"bytes", text.size()}};
    }
    fs::path file;
    try {
      file = resolve_in_root(root, fs::u8path(p["path"].get<std::string>()));
    } catch (const ValidationError& e) {
      throw PermanentError(e.what());  // no tiene sentido reintentar
    }
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec) throw std::runtime_error("archivo no accesible: " + file.string());
    return json{{"algorithm", "sha256"}, {"sha256", sha256_file_hex(file)},
                {"bytes", size}};
  };
  return t;
}

}  // namespace

fs::path resolve_in_root(const fs::path& root, const fs::path& candidate) {
  std::error_code ec;
  const fs::path canon_root = fs::weakly_canonical(root, ec);
  if (ec) throw ValidationError("directorio raiz invalido");
  const fs::path full = fs::weakly_canonical(canon_root / candidate, ec);
  if (ec) throw ValidationError("ruta invalida");
  const std::string r = comparable(canon_root);
  const std::string f = comparable(full);
  const bool inside =
      f.size() >= r.size() && f.compare(0, r.size(), r) == 0 &&
      (f.size() == r.size() || r.back() == '/' || f[r.size()] == '/');
  if (!inside) throw ValidationError("la ruta esta fuera del directorio permitido");
  return full;
}

JobTypeRegistry make_default_registry(const fs::path& data_root) {
  JobTypeRegistry reg;
  reg.add(make_sleep());
  reg.add(make_hash_file(data_root));
  reg.add(make_flaky());
  return reg;
}

}  // namespace jq
