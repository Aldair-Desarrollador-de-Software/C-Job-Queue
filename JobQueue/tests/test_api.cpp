#if defined(_WIN32) && !defined(_WIN32_WINNT)
#define _WIN32_WINNT 0x0A00
#endif
#include <catch.hpp>

#include <thread>

#include <httplib.h>

#include "api_server.hpp"
#include "journal.hpp"
#include "test_support.hpp"

using namespace jq;
using namespace testsupport;

namespace {

// Levanta el servicio HTTP real en un puerto libre; lo detiene al destruirse.
struct TestService {
  TempDir root;
  std::shared_ptr<JobTypeRegistry> registry =
      std::make_shared<JobTypeRegistry>(make_default_registry(root.path()));
  JobManager manager;
  ApiServer server;
  int port;
  std::thread thread;

  explicit TestService(bool start_workers)
      : manager(fast_config(2), registry, std::make_unique<Journal>(std::filesystem::path{})),
        server(manager, [] { ApiOptions o; o.port = 0; o.http_threads = 4; return o; }()),
        port(server.bind()) {
    if (start_workers) manager.start();
    thread = std::thread([this] { server.serve(); });
  }
  ~TestService() {
    server.stop();
    thread.join();
    manager.shutdown();
  }
  httplib::Client client() const {
    httplib::Client c("127.0.0.1", port);
    c.set_connection_timeout(2);
    c.set_read_timeout(5);
    return c;
  }
};

json body_of(const httplib::Result& r) { return json::parse(r->body); }

}  // namespace

TEST_CASE("API: crear y consultar un trabajo", "[api]") {
  TestService svc(/*start_workers=*/true);
  auto cli = svc.client();

  auto post = cli.Post("/jobs", R"({"type":"hash_file","payload":{"text":"abc"},"priority":5})",
                       "application/json");
  REQUIRE(post);
  CHECK(post->status == 201);
  const std::string id = body_of(post)["id"];
  CHECK(post->get_header_value("Location") == "/jobs/" + id);

  REQUIRE(svc.manager.wait_idle(std::chrono::seconds(5)));
  auto get = cli.Get("/jobs/" + id);
  REQUIRE(get);
  CHECK(get->status == 200);
  const json job = body_of(get);
  CHECK(job["status"] == "done");
  CHECK(job["priority"] == 5);
  CHECK(job["result"]["sha256"] ==
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST_CASE("API: validacion de entradas devuelve 400", "[api][validation]") {
  TestService svc(false);
  auto cli = svc.client();
  auto post = [&](const std::string& body) {
    auto r = cli.Post("/jobs", body, "application/json");
    REQUIRE(r);
    return std::make_pair(r->status, body_of(r));
  };

  CHECK(post("esto no es json").first == 400);
  CHECK(post("[1,2]").first == 400);
  CHECK(post("{}").first == 400);                                            // falta type
  CHECK(post(R"({"type":5})").first == 400);
  CHECK(post(R"({"type":"nope"})").first == 400);                           // tipo desconocido
  CHECK(post(R"({"type":"sleep","payload":{"ms":10},"priority":0})").first == 400);
  CHECK(post(R"({"type":"sleep","payload":{"ms":10},"priority":6})").first == 400);
  CHECK(post(R"({"type":"sleep","payload":{"ms":10},"priority":"2"})").first == 400);
  CHECK(post(R"({"type":"sleep","payload":{"ms":10},"priority":2.5})").first == 400);
  CHECK(post(R"({"type":"sleep","payload":"x"})").first == 400);
  CHECK(post(R"({"type":"sleep","payload":{"ms":-5}})").first == 400);      // payload invalido
  CHECK(post(R"({"type":"hash_file","payload":{"path":"../../etc/passwd"}})").first == 400);

  const auto err = post("{}").second;
  CHECK(err["error"]["code"] == "bad_request");
  CHECK_FALSE(err["error"]["message"].get<std::string>().empty());

  // Sin priority se usa el valor por defecto.
  CHECK(post(R"({"type":"sleep","payload":{"ms":1}})").first == 201);
}

TEST_CASE("API: 404 y 409", "[api]") {
  TestService svc(false);  // sin workers: los trabajos permanecen en cola
  auto cli = svc.client();

  auto missing = cli.Get("/jobs/00000000-0000-4000-8000-000000000000");
  REQUIRE(missing);
  CHECK(missing->status == 404);
  CHECK(body_of(missing)["error"]["code"] == "not_found");
  CHECK(cli.Delete("/jobs/00000000-0000-4000-8000-000000000000")->status == 404);
  CHECK(cli.Get("/ruta/inexistente")->status == 404);

  auto post = cli.Post("/jobs", R"({"type":"sleep","payload":{"ms":1}})", "application/json");
  const std::string id = body_of(post)["id"];

  auto del = cli.Delete("/jobs/" + id);
  REQUIRE(del);
  CHECK(del->status == 200);
  CHECK(body_of(del)["status"] == "cancelled");

  auto again = cli.Delete("/jobs/" + id);  // ya cancelado
  REQUIRE(again);
  CHECK(again->status == 409);
  CHECK(body_of(again)["error"]["code"] == "conflict");
}

TEST_CASE("API: listado con filtro y paginacion", "[api][list]") {
  TestService svc(false);
  auto cli = svc.client();
  std::vector<std::string> ids;
  for (int i = 0; i < 7; ++i) {
    auto r = cli.Post("/jobs", R"({"type":"sleep","payload":{"ms":1}})", "application/json");
    ids.push_back(body_of(r)["id"]);
  }
  cli.Delete("/jobs/" + ids[0]);

  auto page = cli.Get("/jobs?limit=3&offset=0");
  REQUIRE(page);
  json j = body_of(page);
  CHECK(page->status == 200);
  CHECK(j["total"] == 7);
  CHECK(j["items"].size() == 3);
  CHECK(j["items"][0]["id"] == ids[6]);

  j = body_of(cli.Get("/jobs?limit=3&offset=6"));
  CHECK(j["items"].size() == 1);

  j = body_of(cli.Get("/jobs?status=cancelled"));
  CHECK(j["total"] == 1);
  CHECK(j["items"][0]["id"] == ids[0]);
  CHECK(body_of(cli.Get("/jobs?status=queued"))["total"] == 6);

  CHECK(cli.Get("/jobs?status=raro")->status == 400);
  CHECK(cli.Get("/jobs?limit=0")->status == 400);
  CHECK(cli.Get("/jobs?limit=1000")->status == 400);
  CHECK(cli.Get("/jobs?limit=abc")->status == 400);
  CHECK(cli.Get("/jobs?offset=-1")->status == 400);
}

TEST_CASE("API: stats y health", "[api]") {
  TestService svc(false);
  auto cli = svc.client();
  CHECK(cli.Get("/health")->status == 200);
  const json s = body_of(cli.Get("/stats"));
  CHECK(s["jobs"]["queued"] == 0);
  CHECK(s["accepting"] == true);
}

TEST_CASE("API: 503 al apagarse", "[api][shutdown]") {
  TestService svc(true);
  auto cli = svc.client();
  svc.manager.shutdown();
  auto r = cli.Post("/jobs", R"({"type":"sleep","payload":{"ms":1}})", "application/json");
  REQUIRE(r);
  CHECK(r->status == 503);
  CHECK(cli.Get("/health")->status == 503);
}
