#define CATCH_CONFIG_RUNNER
#include <catch.hpp>

#include "logger.hpp"

int main(int argc, char** argv) {
  jq::Logger::instance().set_level(jq::LogLevel::Off);  // tests silenciosos
  return Catch::Session().run(argc, argv);
}
