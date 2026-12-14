// SHA-256 (FIPS 180-4) sin dependencias externas.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace jq {

class Sha256 {
 public:
  Sha256() { reset(); }
  void reset();
  void update(const void* data, std::size_t len);
  // Finaliza y devuelve el digest en hexadecimal. Tras llamarla, usar reset().
  std::string hex_digest();

 private:
  void process_block(const std::uint8_t* block);
  std::array<std::uint32_t, 8> h_{};
  std::array<std::uint8_t, 64> buf_{};
  std::size_t buf_len_ = 0;
  std::uint64_t total_len_ = 0;
};

std::string sha256_hex(std::string_view data);
// Lee el archivo por bloques. Lanza std::runtime_error si no se puede leer.
std::string sha256_file_hex(const std::filesystem::path& file);

}  // namespace jq
