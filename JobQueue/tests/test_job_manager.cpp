#include <catch.hpp>

#include <algorithm>
#include <atomic>
#include <thread>

#include "journal.hpp"
#include "test_support.hpp"

using namespace jq;
using namespace testsupport;
using std::chrono::milliseconds;
using std::chrono::seconds;

namespace {

// Registro de pruebas con tipos instrumentados.
struct Fixture {
  std::mutex m;
  std::vector<std::string> order;  // orden en que se ejecutaron los "record"
  Gate gate;
  std::shared_ptr<JobTypeRegistry> registry = std::make_shared<JobTypeRegistry>();

  explicit Fixture() {
    registry->add(simple_type("record", [this](const json& p, const ExecutionContext&) {
      std::lock_guard<std::mutex> lk(m);
      order.push_back(p.at("tag").get<std::string>());
      return json{{"ok", true}};
    }));
    registry->add(simple_type("gate", [this](const json&, const ExecutionContext&) {
      gate.arrive();
      gate.wait_open();
      return json{{"ok", true}};
    }));
    registry->add(simple_type("fail", [](const json&, const ExecutionContext&) -> json {
      throw std::runtime_error("siempre falla");
    }));
    registry->add(simple_type("fatal", [](const json&, const ExecutionContext&) -> json {
      throw PermanentError("no reintentar");
    }));
  }

  std::unique_ptr<JobManager> make(ManagerConfig cfg, std::filesystem::path journal = {}) {
    return std::make_unique<JobManager>(cfg, registry, std::make_unique<Journal>(journal));
  }
};

}  // namespace

TEST_CASE("mayor prioridad primero y FIFO a igual prioridad", "[manager][order]") {
  Fixture f;
  auto mgr = f.make(fast_config(1));  // 1 worker => orden determinista
  const std::vector<std::pair<std::string, int>> input = {
      {"a", 1}, {"b", 5}, {"c", 3}, {"d", 5}, {"e", 3}, {"f", 1}, {"g", 5}};
  for (const auto& [tag, prio] : input) mgr->submit("record", {{"tag", tag}}, prio);

  mgr->start();
  REQUIRE(mgr->wait_idle(seconds(5)));
  const std::vector<std::string> expected = {"b", "d", "g", "c", "e", "a", "f"};
  CHECK(f.order == expected);
}

TEST_CASE("validacion al encolar", "[manager][validation]") {
  Fixture f;
  auto mgr = f.make(fast_config(1));
  CHECK_THROWS_AS(mgr->submit("no_existe", json::object(), 3), ValidationError);
  CHECK_THROWS_AS(mgr->submit("record", {{"tag", "x"}}, 0), ValidationError);
  CHECK_THROWS_AS(mgr->submit("record", {{"tag", "x"}}, 6), ValidationError);
  CHECK_THROWS_AS(mgr->submit("record", json::array(), 3), ValidationError);
  CHECK(mgr->stats().counts[0] == 0);
}

TEST_CASE("estados y cancelacion", "[manager][cancel]") {
  Fixture f;
  auto mgr = f.make(fast_config(1));

  const auto id1 = mgr->submit("gate", json::object(), 5);
  const auto id2 = mgr->submit("record", {{"tag", "cancelado"}}, 3);
  const auto id3 = mgr->submit("record", {{"tag", "ejecutado"}}, 1);
  CHECK(mgr->get(id1)->status == JobStatus::Queued);

  mgr->start();
  REQUIRE(f.gate.wait_arrived(1));
  CHECK(mgr->get(id1)->status == JobStatus::Running);
  CHECK(mgr->get(id1)->attempts == 1);

  // Un trabajo en ejecucion no se puede cancelar.
  CHECK(mgr->cancel(id1) == CancelOutcome::NotCancellable);
  // Uno en cola si, solo una vez.
  Job snap;
  CHECK(mgr->cancel(id2, &snap) == CancelOutcome::Cancelled);
  CHECK(snap.status == JobStatus::Cancelled);
  CHECK(mgr->cancel(id2) == CancelOutcome::NotCancellable);
  CHECK(mgr->cancel("00000000-0000-0000-0000-000000000000") == CancelOutcome::NotFound);

  f.gate.open();
  REQUIRE(mgr->wait_idle(seconds(5)));
  CHECK(mgr->get(id1)->status == JobStatus::Done);
  CHECK(mgr->get(id2)->status == JobStatus::Cancelled);
  CHECK(mgr->get(id3)->status == JobStatus::Done);
  CHECK(mgr->cancel(id1) == CancelOutcome::NotCancellable);  // ya termino
  CHECK(f.order == std::vector<std::string>{"ejecutado"});   // el cancelado jamas corrio
}

TEST_CASE("reintentos con espera exponencial", "[manager][retry]") {
  Fixture f;
  auto cfg = fast_config(2);
  cfg.retry_base = milliseconds(40);  // esperas: 40 ms, 80 ms
  auto mgr = f.make(cfg);

  SECTION("un fallo transitorio termina en done") {
    const auto t0 = std::chrono::steady_clock::now();
    // flaky real del registro por defecto
    TempDir root;
    auto reg = std::make_shared<JobTypeRegistry>(make_default_registry(root.path()));
    JobManager m(cfg, reg, std::make_unique<Journal>(std::filesystem::path{}));
    m.start();
    const auto id = m.submit("flaky", {{"fail_times", 2}}, 3);
    REQUIRE(m.wait_idle(seconds(5)));
    const auto job = *m.get(id);
    CHECK(job.status == JobStatus::Done);
    CHECK(job.attempts == 3);
    CHECK(job.result["succeeded_on_attempt"] == 3);
    const auto elapsed = std::chrono::steady_clock::now() - t0;
    CHECK(elapsed >= milliseconds(40 + 80));  // respeto el backoff
    CHECK(m.stats().retries_total == 2);
  }

  SECTION("un fallo persistente agota 1 + 3 intentos y queda failed") {
    mgr->start();
    const auto id = mgr->submit("fail", json::object(), 3);
    REQUIRE(mgr->wait_idle(seconds(5)));
    const auto job = *mgr->get(id);
    CHECK(job.status == JobStatus::Failed);
    CHECK(job.attempts == 4);
    CHECK(job.error == "siempre falla");
  }

  SECTION("un error permanente no se reintenta") {
    mgr->start();
    const auto id = mgr->submit("fatal", json::object(), 3);
    REQUIRE(mgr->wait_idle(seconds(5)));
    CHECK(mgr->get(id)->status == JobStatus::Failed);
    CHECK(mgr->get(id)->attempts == 1);
  }

  SECTION("un trabajo esperando su reintento se puede cancelar") {
    auto slow = fast_config(1);
    slow.retry_base = seconds(30);
    auto m = f.make(slow);
    m->start();
    const auto id = m->submit("fail", json::object(), 3);
    for (int i = 0; i < 500 && m->stats().waiting_retry == 0; ++i)
      std::this_thread::sleep_for(milliseconds(10));
    REQUIRE(m->stats().waiting_retry == 1);
    CHECK(m->cancel(id) == CancelOutcome::Cancelled);
    CHECK(m->stats().waiting_retry == 0);
    CHECK(m->wait_idle(seconds(2)));
  }
}

TEST_CASE("stress: submit, cancel y lecturas concurrentes", "[manager][concurrency]") {
  constexpr int kSubmitters = 6, kPerSubmitter = 200, kTotal = kSubmitters * kPerSubmitter;
  std::vector<std::atomic<int>> executed(kTotal);
  for (auto& e : executed) e = 0;

  auto reg = std::make_shared<JobTypeRegistry>();
  reg->add(simple_type("count", [&](const json& p, const ExecutionContext&) {
    executed[p.at("n").get<int>()].fetch_add(1);
    return json{{"n", p.at("n")}};
  }));
  JobManager mgr(fast_config(4), reg, std::make_unique<Journal>(std::filesystem::path{}));
  mgr.start();

  // Ids publicados por los productores (n -> id), protegidos por su propio mutex.
  std::mutex pub_m;
  std::vector<std::pair<int, std::string>> published;
  std::atomic<int> producers_left{kSubmitters};
  std::atomic<int> cancelled_ok{0};
  std::mutex cancelled_m;
  std::vector<int> cancelled_ns;

  std::vector<std::thread> threads;
  for (int s = 0; s < kSubmitters; ++s) {
    threads.emplace_back([&, s] {
      for (int i = 0; i < kPerSubmitter; ++i) {
        const int n = s * kPerSubmitter + i;
        const std::string id = mgr.submit("count", {{"n", n}}, 1 + (n % 5));
        std::lock_guard<std::mutex> lk(pub_m);
        published.emplace_back(n, id);
      }
      --producers_left;
    });
  }
  for (int c = 0; c < 2; ++c) {  // cancelan mientras se encola y se ejecuta
    threads.emplace_back([&, c] {
      std::mt19937 rng(1000 + c);
      while (producers_left.load() > 0) {
        std::pair<int, std::string> pick;
        {
          std::lock_guard<std::mutex> lk(pub_m);
          if (published.empty()) continue;
          pick = published[rng() % published.size()];
        }
        if (mgr.cancel(pick.second) == CancelOutcome::Cancelled) {
          ++cancelled_ok;
          std::lock_guard<std::mutex> lk(cancelled_m);
          cancelled_ns.push_back(pick.first);
        }
      }
    });
  }
  threads.emplace_back([&] {  // lector
    while (producers_left.load() > 0) {
      (void)mgr.list(std::nullopt, 20, 0);
      (void)mgr.stats();
    }
  });
  for (auto& t : threads) t.join();

  REQUIRE(mgr.wait_idle(seconds(30)));
  REQUIRE(published.size() == static_cast<std::size_t>(kTotal));

  int done = 0, cancelled = 0;
  for (const auto& [n, id] : published) {
    const auto job = mgr.get(id);
    REQUIRE(job);
    if (job->status == JobStatus::Done) {
      ++done;
      CHECK(executed[n].load() == 1);  // exactamente una vez
    } else {
      REQUIRE(job->status == JobStatus::Cancelled);
      ++cancelled;
      CHECK(executed[n].load() == 0);  // un cancelado nunca corre
    }
  }
  CHECK(done + cancelled == kTotal);
  CHECK(cancelled == cancelled_ok.load());  // cada cancelacion exitosa ocurrio una sola vez
  const Stats st = mgr.stats();
  CHECK(st.counts[static_cast<int>(JobStatus::Done)] == static_cast<std::size_t>(done));
  CHECK(st.counts[static_cast<int>(JobStatus::Cancelled)] == static_cast<std::size_t>(cancelled));
  CHECK(st.counts[static_cast<int>(JobStatus::Queued)] == 0);
  CHECK(st.counts[static_cast<int>(JobStatus::Running)] == 0);
}

TEST_CASE("paginacion y filtro de list()", "[manager][list]") {
  Fixture f;
  auto mgr = f.make(fast_config(1));
  std::vector<std::string> ids;
  for (int i = 0; i < 10; ++i) ids.push_back(mgr->submit("record", {{"tag", std::to_string(i)}}, 3));
  mgr->cancel(ids[0]);
  mgr->cancel(ids[1]);

  auto all = mgr->list(std::nullopt, 4, 0);
  CHECK(all.total == 10);
  REQUIRE(all.items.size() == 4);
  CHECK(all.items[0].id == ids[9]);  // mas reciente primero

  auto page3 = mgr->list(std::nullopt, 4, 8);
  CHECK(page3.items.size() == 2);

  auto cancelled = mgr->list(JobStatus::Cancelled, 50, 0);
  CHECK(cancelled.total == 2);
  CHECK(cancelled.items.size() == 2);
  CHECK(mgr->list(JobStatus::Done, 50, 0).items.empty());
}

TEST_CASE("contrapresion: la cola tiene un maximo", "[manager]") {
  Fixture f;
  auto cfg = fast_config(1);
  cfg.max_queued = 2;
  auto mgr = f.make(cfg);
  mgr->submit("record", {{"tag", "1"}}, 3);
  mgr->submit("record", {{"tag", "2"}}, 3);
  CHECK_THROWS_AS(mgr->submit("record", {{"tag", "3"}}, 3), QueueFullError);
}

TEST_CASE("apagado ordenado", "[manager][shutdown]") {
  TempDir dir;
  const auto journal = dir.path() / "j.log";
  Fixture f;
  std::string running_id, queued_id;
  {
    auto mgr = f.make(fast_config(1), journal);
    running_id = mgr->submit("gate", json::object(), 5);
    queued_id = mgr->submit("record", {{"tag", "pendiente"}}, 1);
    mgr->start();
    REQUIRE(f.gate.wait_arrived(1));

    std::thread stopper([&] { mgr->shutdown(); });
    for (int i = 0; i < 500 && mgr->stats().accepting; ++i)
      std::this_thread::sleep_for(milliseconds(5));

    // Con el apagado en curso ya no se aceptan trabajos...
    CHECK_THROWS_AS(mgr->submit("record", {{"tag", "tarde"}}, 3), ShutdownError);
    // ...y el trabajo en curso sigue bloqueando el apagado hasta que termine.
    CHECK(mgr->get(running_id)->status == JobStatus::Running);
    f.gate.open();
    stopper.join();

    CHECK(mgr->get(running_id)->status == JobStatus::Done);   // el en curso termino
    CHECK(mgr->get(queued_id)->status == JobStatus::Queued);  // el pendiente no arranco
    CHECK(f.order.empty());
    CHECK_NOTHROW(mgr->shutdown());  // idempotente
  }
  // Al reiniciar, el trabajo pendiente se recupera y se ejecuta.
  auto mgr2 = f.make(fast_config(1), journal);
  CHECK(mgr2->get(running_id)->status == JobStatus::Done);
  REQUIRE(mgr2->get(queued_id));
  mgr2->start();
  REQUIRE(mgr2->wait_idle(seconds(5)));
  CHECK(mgr2->get(queued_id)->status == JobStatus::Done);
  CHECK(f.order == std::vector<std::string>{"pendiente"});
}

TEST_CASE("recuperacion tras reinicio", "[manager][persistence]") {
  TempDir dir;
  const auto journal = dir.path() / "j.log";
  Fixture f;

  std::vector<std::string> ids;
  {
    auto mgr = f.make(fast_config(1), journal);  // sin start(): todo queda en cola
    ids.push_back(mgr->submit("record", {{"tag", "bajo"}}, 1));
    ids.push_back(mgr->submit("record", {{"tag", "alto1"}}, 5));
    ids.push_back(mgr->submit("record", {{"tag", "alto2"}}, 5));
    mgr->cancel(ids[0]);  // un cancelado tambien debe sobrevivir
  }

  // Simula un corte: un trabajo que estaba 'running' cuando murio el proceso.
  {
    Journal j(journal);
    Job crashed;
    crashed.id = "11111111-1111-4111-8111-111111111111";
    crashed.type = "record"; crashed.payload = {{"tag", "interrumpido"}};
    crashed.priority = 4; crashed.status = JobStatus::Running; crashed.attempts = 1;
    crashed.seq = 100; crashed.created_at_ms = crashed.updated_at_ms = now_ms();
    j.append(crashed);
  }

  auto mgr = f.make(fast_config(1), journal);
  CHECK(mgr->get(ids[0])->status == JobStatus::Cancelled);
  CHECK(mgr->get(ids[1])->status == JobStatus::Queued);
  const auto crashed = mgr->get("11111111-1111-4111-8111-111111111111");
  REQUIRE(crashed);
  CHECK(crashed->status == JobStatus::Queued);  // running -> queued

  mgr->start();
  REQUIRE(mgr->wait_idle(seconds(5)));
  // prioridad 5 (FIFO) -> prioridad 4 (recuperado) ; el cancelado no corre
  CHECK(f.order == std::vector<std::string>{"alto1", "alto2", "interrumpido"});

  // Los ids/seq nuevos no chocan con los recuperados.
  const auto fresh = mgr->submit("record", {{"tag", "nuevo"}}, 3);
  CHECK(std::find(ids.begin(), ids.end(), fresh) == ids.end());
  REQUIRE(mgr->wait_idle(seconds(5)));
  CHECK(f.order.back() == "nuevo");
}

TEST_CASE("un trabajo interrumpido sin intentos restantes pasa a failed", "[manager][persistence]") {
  TempDir dir;
  const auto journal = dir.path() / "j.log";
  Fixture f;
  {
    Journal j(journal);
    Job crashed;
    crashed.id = "22222222-2222-4222-8222-222222222222";
    crashed.type = "record"; crashed.payload = {{"tag", "x"}};
    crashed.status = JobStatus::Running; crashed.attempts = 4; crashed.seq = 1;
    crashed.created_at_ms = crashed.updated_at_ms = now_ms();
    j.append(crashed);
  }
  auto mgr = f.make(fast_config(1), journal);
  CHECK(mgr->get("22222222-2222-4222-8222-222222222222")->status == JobStatus::Failed);
}
