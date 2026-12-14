#include <catch.hpp>
#include <fstream>

#include "sha256.hpp"
#include "test_support.hpp"

using namespace jq;

TEST_CASE("SHA-256 coincide con los vectores oficiales", "[sha256]") {
  CHECK(sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

TEST_CASE("SHA-256 incremental equivale al de una sola pasada", "[sha256]") {
  const std::string data(1000000, 'a');
  Sha256 s;
  for (std::size_t i = 0; i < data.size(); i += 777)
    s.update(data.data() + i, std::min<std::size_t>(777, data.size() - i));
  const std::string incremental = s.hex_digest();
  CHECK(incremental == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  CHECK(incremental == sha256_hex(data));
}

TEST_CASE("sha256_file_hex lee archivos y falla con los inexistentes", "[sha256]") {
  testsupport::TempDir dir;
  const auto file = dir.path() / "a.txt";
  { std::ofstream(file, std::ios::binary) << "abc"; }
  CHECK(sha256_file_hex(file) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK_THROWS_AS(sha256_file_hex(dir.path() / "nope.txt"), std::runtime_error);
}
