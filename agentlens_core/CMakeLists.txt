cmake_minimum_required(VERSION 3.16)
project(agentlens CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(agentlens_core
    agent_configs/config_files.cpp
    traversal/read_files.cpp
    agent_configs/config_types.cpp
    parsers/json_parser.cpp
    parsers/yaml_parser.cpp
    parsers/toml_parser.cpp
    parsers/frontmatter.cpp
    parsers/config_data.cpp
    parsers/starlark_parser.cpp
    analytics/structure.cpp
    analytics/permissions.cpp
    analytics/permissions_claude.cpp
    analytics/permissions_codex.cpp
    analytics/permissions_gemini.cpp
    analytics/permissions_cursor.cpp
    analytics/permissions_copilot.cpp
    analytics/permissions_shared.cpp
    analytics/permissions_compare.cpp)
target_include_directories(agentlens_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(agentlens_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(agentlens main.cpp)
target_link_libraries(agentlens PRIVATE agentlens_core)
target_compile_options(agentlens PRIVATE -Wall -Wextra -Wpedantic)

# Tests
include(FetchContent)
FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip)
FetchContent_MakeAvailable(googletest)

FetchContent_Declare(json URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz)
FetchContent_MakeAvailable(json)

enable_testing()
add_executable(agentlens_tests
    tests/config_files_test.cpp
    tests/structure_test.cpp
    tests/parsers_test.cpp
    tests/permissions_test.cpp)
target_link_libraries(agentlens_tests PRIVATE agentlens_core GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(agentlens_tests)

# Parsers for the configuration files' YAML (frontmatter, workflows) and TOML (Codex, Gemini).
# Only the parsers' .cpp files use them: the headers give everything as nlohmann::json.
set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_CONTRIB OFF CACHE BOOL "" FORCE)
set(YAML_CPP_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(yaml-cpp
    URL https://github.com/jbeder/yaml-cpp/archive/refs/tags/yaml-cpp-0.9.0.zip)
FetchContent_MakeAvailable(yaml-cpp)

FetchContent_Declare(tomlplusplus
    URL https://github.com/marzer/tomlplusplus/archive/refs/tags/v3.5.2.zip)
FetchContent_MakeAvailable(tomlplusplus)

target_link_libraries(agentlens_core PUBLIC nlohmann_json::nlohmann_json)
target_link_libraries(agentlens_core PRIVATE yaml-cpp::yaml-cpp tomlplusplus::tomlplusplus)
target_link_libraries(agentlens_core PRIVATE agentlens_utils)
