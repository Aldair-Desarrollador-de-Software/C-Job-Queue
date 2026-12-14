#include <catch.hpp>
#include <fstream>

#include "job_types.hpp"
#include "test_support.hpp"

using namespace jq;

TEST_CASE("validacion de payloads por tipo", "[types]") {
  testsupport::TempDir root;
  const auto reg = make_default_registry(root.path());

  const JobType* sleep = reg.find("sleep");
  REQUIRE(sleep);
  CHECK_NOTHROW(sleep->validate({{"ms", 10}}));
  CHECK_THROWS_AS(sleep->validate(json::object()), ValidationError);
  CHECK_THROWS_AS(sleep->validate({{"ms", -1}}), ValidationError);
  CHECK_THROWS_AS(sleep->validate({{"ms", 60001}}), ValidationError);
  CHECK_THROWS_AS(sleep->validate({{"ms", "10"}}), ValidationError);
  CHECK_THROWS_AS(sleep->validate({{"ms", 1.5}}), ValidationError);

  const JobType* hash = reg.find("hash_file");
  REQUIRE(hash);
  CHECK_NOTHROW(hash->validate({{"text", "x"}}));
  CHECK_THROWS_AS(hash->validate(json::object()), ValidationError);
  CHECK_THROWS_AS(hash->validate({{"text", "x"}, {"path", "a"}}), ValidationError);
  CHECK_THROWS_AS(hash->validate({{"path", 5}}), ValidationError);
  CHECK(reg.find("no_existe") == nullptr);
}

TEST_CASE("hash_file no permite salir del directorio raiz", "[types][security]") {
  testsupport::TempDir root;
  const auto reg = make_default_registry(root.path());
  const JobType* hash = reg.find("hash_file");
  REQUIRE(hash);
  CHECK_THROWS_AS(hash->validate({{"path", "../secreto.txt"}}), ValidationError);
  CHECK_THROWS_AS(hash->validate({{"path", "a/../../secreto.txt"}}), ValidationError);
#ifdef _WIN32
  CHECK_THROWS_AS(hash->validate({{"path", "C:\\Windows\\win.ini"}}), ValidationError);
#else
  CHECK_THROWS_AS(hash->validate({{"path", "/etc/passwd"}}), ValidationError);
#endif
  CHECK_NOTHROW(hash->validate({{"path", "sub/ok.txt"}}));
}

TEST_CASE("hash_file calcula el SHA-256 de un archivo", "[types]") {
  testsupport::TempDir root;
  { std::ofstream(root.path() / "f.txt", std::ios::binary) << "abc"; }
  const auto reg = make_default_registry(root.path());
  const JobType* hash = reg.find("hash_file");
  const json r = hash->run({{"path", "f.txt"}}, ExecutionContext{1});
  CHECK(r["sha256"] == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(r["bytes"] == 3);
  CHECK_THROWS(hash->run({{"path", "no_existe.txt"}}, ExecutionContext{1}));
}

TEST_CASE("flaky falla hasta el intento indicado", "[types]") {
  testsupport::TempDir root;
  const auto reg = make_default_registry(root.path());
  const JobType* flaky = reg.find("flaky");
  const json p = {{"fail_times", 2}};
  CHECK_THROWS(flaky->run(p, ExecutionContext{1}));
  CHECK_THROWS(flaky->run(p, ExecutionContext{2}));
  CHECK(flaky->run(p, ExecutionContext{3})["succeeded_on_attempt"] == 3);
}
