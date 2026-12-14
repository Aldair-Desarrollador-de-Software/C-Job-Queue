cmake_minimum_required(VERSION 3.14)
project(job_queue_service VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(JQ_BUILD_TESTS "Compilar las pruebas" ON)
option(JQ_TSAN "Compilar con ThreadSanitizer (solo GCC/Clang en Linux/macOS)" OFF)
option(JQ_ASAN "Compilar con AddressSanitizer + UBSan" OFF)

find_package(Threads REQUIRED)

# Biblioteca con toda la logica; la usan el ejecutable y las pruebas.
add_library(jq_core STATIC
  src/job.cpp
  src/logger.cpp
  src/sha256.cpp
  src/job_types.cpp
  src/journal.cpp
  src/job_manager.cpp
  src/api_server.cpp
  src/config.cpp)
target_include_directories(jq_core PUBLIC src)
# SYSTEM: las cabeceras de terceros no generan advertencias.
target_include_directories(jq_core SYSTEM PUBLIC third_party)
target_link_libraries(jq_core PUBLIC Threads::Threads)
if(WIN32)
  target_link_libraries(jq_core PUBLIC ws2_32 wsock32)
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9.1)
  target_link_libraries(jq_core PUBLIC stdc++fs)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(jq_core PUBLIC -Wall -Wextra -Wpedantic)
  if(JQ_TSAN)
    target_compile_options(jq_core PUBLIC -fsanitize=thread -g -O1)
    target_link_options(jq_core PUBLIC -fsanitize=thread)
  elseif(JQ_ASAN)
    target_compile_options(jq_core PUBLIC -fsanitize=address,undefined -g -O1)
    target_link_options(jq_core PUBLIC -fsanitize=address,undefined)
  endif()
elseif(MSVC)
  target_compile_options(jq_core PUBLIC /W4 /utf-8)
endif()

add_executable(jobqueued src/main.cpp)
target_link_libraries(jobqueued PRIVATE jq_core)
add_custom_command(TARGET jobqueued POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_SOURCE_DIR}/web $<TARGET_FILE_DIR:jobqueued>/web
  COMMENT "Copiando el panel web junto al ejecutable")

if(JQ_BUILD_TESTS)
  enable_testing()
  add_executable(jq_tests
    tests/test_main.cpp
    tests/test_sha256.cpp
    tests/test_job_types.cpp
    tests/test_journal.cpp
    tests/test_job_manager.cpp
    tests/test_api.cpp)
  target_link_libraries(jq_tests PRIVATE jq_core)
  add_test(NAME jq_tests COMMAND jq_tests)
endif()
