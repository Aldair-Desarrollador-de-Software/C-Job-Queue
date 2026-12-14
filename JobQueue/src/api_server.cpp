// httplib necesita definir la version minima de Windows antes de incluirse.
#if defined(_WIN32) && !defined(_WIN32_WINNT)
#define _WIN32_WINNT 0x0A00
#endif
#include "api_server.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <regex>

#include <httplib.h>

#include "errors.hpp"
#include "logger.hpp"

namespace jq {

namespace {

constexpr const char* kJson = "application/json; charset=utf-8";

void send_json(httplib::Response& res, int status, const json& body) {
  res.status = status;
  res.set_header("Cache-Control", "no-store");
  res.set_content(dump_json(body), kJson);
}

const char* error_code_for(int status) {
  switch (status) {
    case 400: return "bad_request";
    case 404: return "not_found";
    case 405: return "method_not_allowed";
    case 409: return "conflict";
    case 413: return "payload_too_large";
    case 429: return "queue_full";
    case 503: return "shutting_down";
    default: return status >= 500 ? "internal_error" : "error";
  }
}

void send_error(httplib::Response& res, int status, const std::string& message) {
  send_json(res, status, {{"error", {{"code", error_code_for(status)}, {"message", message}}}});
}

// Entero >= 0 estricto (solo digitos). Devuelve nullopt si es invalido.
std::optional<std::size_t> parse_uint(const std::string& s) {
  if (s.empty() || s.size() > 9) return std::nullopt;
  std::size_t v = 0;
  const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  if (ec != std::errc() || p != s.data() + s.size()) return std::nullopt;
  return v;
}

}  // namespace

struct ApiServer::Impl {
  Impl(JobManager& m, ApiOptions o) : manager(m), opts(std::move(o)) {}

  JobManager& manager;
  ApiOptions opts;
  httplib::Server svr;
  std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();

  void install_routes();
  void post_job(const httplib::Request&, httplib::Response&);
  void get_job(const httplib::Request&, httplib::Response&);
  void list_jobs(const httplib::Request&, httplib::Response&);
  void delete_job(const httplib::Request&, httplib::Response&);
  void get_stats(const httplib::Request&, httplib::Response&);
};

void ApiServer::Impl::post_job(const httplib::Request& req, httplib::Response& res) {
  json body = json::parse(req.body, nullptr, /*allow_exceptions=*/false);
  if (body.is_discarded() || !body.is_object())
    return send_error(res, 400, "el cuerpo debe ser un objeto JSON valido");

  if (!body.contains("type") || !body["type"].is_string() ||
      body["type"].get<std::string>().empty())
    return send_error(res, 400, "'type' es obligatorio y debe ser una cadena");

  json payload = json::object();
  if (body.contains("payload") && !body["payload"].is_null()) {
    if (!body["payload"].is_object())
      return send_error(res, 400, "'payload' debe ser un objeto JSON");
    payload = body["payload"];
  }

  int priority = 3;  // valor por defecto
  if (body.contains("priority")) {
    const json& p = body["priority"];
    if (!p.is_number_integer())
      return send_error(res, 400, "'priority' debe ser un entero entre 1 y 5");
    const double d = p.get<double>();
    if (d < 1 || d > 5) return send_error(res, 400, "'priority' debe estar entre 1 y 5");
    priority = static_cast<int>(d);
  }

  try {
    const std::string id =
        manager.submit(body["type"].get<std::string>(), std::move(payload), priority);
    res.set_header("Location", "/jobs/" + id);
    send_json(res, 201, {{"id", id}, {"status", "queued"}});
  } catch (const ValidationError& e) {
    send_error(res, 400, e.what());
  } catch (const QueueFullError& e) {
    res.set_header("Retry-After", "5");
    send_error(res, 429, e.what());
  } catch (const ShutdownError& e) {
    send_error(res, 503, e.what());
  }
}

void ApiServer::Impl::get_job(const httplib::Request& req, httplib::Response& res) {
  const auto job = manager.get(req.matches[1]);
  if (!job) return send_error(res, 404, "trabajo no encontrado");
  send_json(res, 200, to_api_json(*job));
}

void ApiServer::Impl::list_jobs(const httplib::Request& req, httplib::Response& res) {
  std::optional<JobStatus> status;
  if (req.has_param("status")) {
    status = parse_status(req.get_param_value("status"));
    if (!status)
      return send_error(res, 400,
                        "'status' debe ser queued, running, done, failed o cancelled");
  }
  std::size_t limit = 50, offset = 0;
  if (req.has_param("limit")) {
    const auto v = parse_uint(req.get_param_value("limit"));
    if (!v || *v < 1 || *v > 200)
      return send_error(res, 400, "'limit' debe ser un entero entre 1 y 200");
    limit = *v;
  }
  if (req.has_param("offset")) {
    const auto v = parse_uint(req.get_param_value("offset"));
    if (!v) return send_error(res, 400, "'offset' debe ser un entero >= 0");
    offset = *v;
  }

  const ListResult r = manager.list(status, limit, offset);
  json items = json::array();
  for (const Job& j : r.items) items.push_back(to_api_json(j));
  send_json(res, 200, {{"items", std::move(items)}, {"total", r.total},
                       {"limit", limit}, {"offset", offset}});
}

void ApiServer::Impl::delete_job(const httplib::Request& req, httplib::Response& res) {
  Job snapshot;
  switch (manager.cancel(req.matches[1], &snapshot)) {
    case CancelOutcome::Cancelled: return send_json(res, 200, to_api_json(snapshot));
    case CancelOutcome::NotFound: return send_error(res, 404, "trabajo no encontrado");
    case CancelOutcome::NotCancellable:
      return send_error(res, 409,
                        "solo se pueden cancelar trabajos en estado 'queued'");
  }
}

void ApiServer::Impl::get_stats(const httplib::Request&, httplib::Response& res) {
  const Stats s = manager.stats();
  json counts = json::object();
  for (std::size_t i = 0; i < kStatusCount; ++i)
    counts[to_string(static_cast<JobStatus>(i))] = s.counts[i];
  const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::steady_clock::now() - started).count();
  send_json(res, 200, {{"jobs", counts}, {"workers", s.workers},
                       {"waiting_retry", s.waiting_retry},
                       {"retries_total", s.retries_total},
                       {"completed_total", s.completed_total},
                       {"accepting", s.accepting}, {"uptime_seconds", uptime}});
}

void ApiServer::Impl::install_routes() {
  const char* id_re = R"(/jobs/([A-Za-z0-9-]{1,64}))";
  svr.Post("/jobs", [this](const auto& q, auto& r) { post_job(q, r); });
  svr.Get("/jobs", [this](const auto& q, auto& r) { list_jobs(q, r); });
  svr.Get(id_re, [this](const auto& q, auto& r) { get_job(q, r); });
  svr.Delete(id_re, [this](const auto& q, auto& r) { delete_job(q, r); });
  svr.Get("/stats", [this](const auto& q, auto& r) { get_stats(q, r); });
  svr.Get("/health", [this](const auto&, auto& r) {
    const bool ok = manager.stats().accepting;
    send_json(r, ok ? 200 : 503, {{"status", ok ? "ok" : "shutting_down"}});
  });

  svr.set_error_handler([](const httplib::Request&, httplib::Response& res) {
    if (res.body.empty()) send_error(res, res.status, "error " + std::to_string(res.status));
  });
  svr.set_exception_handler(
      [](const httplib::Request&, httplib::Response& res, std::exception_ptr ep) {
        std::string what = "error interno";
        try { if (ep) std::rethrow_exception(ep); }
        catch (const std::exception& e) { what = e.what(); }
        catch (...) {}
        log_error("http.unhandled_exception", {{"what", what}});
        send_error(res, 500, "error interno del servidor");
      });
  svr.set_logger([](const httplib::Request& req, const httplib::Response& res) {
    log_debug("http.request", {{"method", req.method}, {"path", req.path},
                                {"status", res.status}});
  });

  svr.set_payload_max_length(opts.max_body_bytes);
  const std::size_t threads = std::max<std::size_t>(opts.http_threads, 1);
  svr.new_task_queue = [threads] { return new httplib::ThreadPool(threads); };

  std::error_code ec;
  if (!opts.web_dir.empty() && std::filesystem::is_directory(opts.web_dir, ec)) {
    svr.set_mount_point("/", opts.web_dir.string());
  } else {
    svr.Get("/", [](const httplib::Request&, httplib::Response& res) {
      send_json(res, 200, {{"service", "jobqueued"},
                           {"note", "panel web no encontrado; use --web-dir"}});
    });
  }
}

ApiServer::ApiServer(JobManager& manager, ApiOptions options)
    : impl_(std::make_unique<Impl>(manager, std::move(options))) {
  impl_->install_routes();
}

ApiServer::~ApiServer() { stop(); }

int ApiServer::bind() {
  const auto& o = impl_->opts;
  if (o.port == 0) {
    const int p = impl_->svr.bind_to_any_port(o.host);
    if (p < 0) throw std::runtime_error("no se pudo enlazar " + o.host);
    return p;
  }
  if (!impl_->svr.bind_to_port(o.host, o.port))
    throw std::runtime_error("no se pudo enlazar " + o.host + ":" + std::to_string(o.port) +
                             " (puerto en uso?)");
  return o.port;
}

void ApiServer::serve() { impl_->svr.listen_after_bind(); }

void ApiServer::stop() { impl_->svr.stop(); }

}  // namespace jq
