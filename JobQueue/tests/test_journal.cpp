#include <catch.hpp>
#include <fstream>

#include "journal.hpp"
#include "test_support.hpp"

using namespace jq;

namespace {
Job make_job(const std::string& id, std::uint64_t seq, JobStatus st = JobStatus::Queued) {
  Job j;
  j.id = id; j.type = "sleep"; j.payload = {{"ms", 1}}; j.priority = 3;
  j.status = st; j.seq = seq; j.created_at_ms = j.updated_at_ms = 1000;
  return j;
}
}  // namespace

TEST_CASE("el journal conserva el ultimo estado de cada trabajo", "[journal]") {
  testsupport::TempDir dir;
  const auto path = dir.path() / "j.log";
  {
    Journal j(path);
    j.rewrite({});
    j.append(make_job("a", 1));
    j.append(make_job("b", 2));
    j.append(make_job("a", 1, JobStatus::Done));
  }
  Journal reader(path);
  const auto jobs = reader.load();
  REQUIRE(jobs.size() == 2);
  CHECK(jobs[0].id == "a");
  CHECK(jobs[0].status == JobStatus::Done);
  CHECK(jobs[1].id == "b");
}

TEST_CASE("el journal ignora lineas corruptas o truncadas", "[journal]") {
  testsupport::TempDir dir;
  const auto path = dir.path() / "j.log";
  {
    Journal j(path);
    j.rewrite({});
    j.append(make_job("ok", 1));
  }
  { std::ofstream(path, std::ios::app) << "basura que no es json\n{\"id\":\"cortado\",\"ty"; }
  Journal reader(path);
  const auto jobs = reader.load();
  REQUIRE(jobs.size() == 1);
  CHECK(jobs[0].id == "ok");
}

TEST_CASE("rewrite reemplaza el contenido de forma atomica", "[journal]") {
  testsupport::TempDir dir;
  const auto path = dir.path() / "j.log";
  Journal j(path);
  j.rewrite({make_job("a", 1), make_job("b", 2)});
  j.append(make_job("c", 3));
  j.rewrite({make_job("z", 9)});
  Journal reader(path);
  const auto jobs = reader.load();
  REQUIRE(jobs.size() == 1);
  CHECK(jobs[0].id == "z");
  CHECK_FALSE(std::filesystem::exists(path.string() + ".tmp"));
}

TEST_CASE("un journal deshabilitado funciona solo en memoria", "[journal]") {
  Journal j{std::filesystem::path{}};
  CHECK_FALSE(j.enabled());
  CHECK_NOTHROW(j.append(make_job("a", 1)));
  CHECK(j.load().empty());
}
