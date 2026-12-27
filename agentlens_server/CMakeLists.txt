cmake_minimum_required(VERSION 3.16)
project(agentlens_server CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(HTTPLIB_REQUIRE_OPENSSL ON CACHE BOOL "" FORCE)

set(snapshot_sources
    github/commit.cpp
    github/rate_limit.cpp
    snapshot/repo_snapshot.cpp
    snapshot/store.cpp)

set(analytics_sources
    analytics/drift.cpp
    analytics/introductions.cpp
    analytics/permission_history.cpp
    analytics/code_evolution.cpp
    analytics/references.cpp
    analytics/topics.cpp)

add_executable(agentlens_server 
                main.cpp
                handlers/handler_common.cpp
                handlers/repo_handlers.cpp
                handlers/commits_handler.cpp
                handlers/code_evolution_handler.cpp
                handlers/references_handler.cpp
                handlers/topics_handler.cpp
                handlers/permissions_handler.cpp
                core/analyze.cpp
                core/repo_tree.cpp
                github/request.cpp
                ${snapshot_sources}
                ${analytics_sources}
                logging/logging.cpp)
target_compile_options(agentlens_server PRIVATE -Wall -Wextra -Wpedantic)

# Dependencies
include(FetchContent)
FetchContent_Declare(cpp-httplib
    URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.67.0.zip)
FetchContent_MakeAvailable(cpp-httplib)

FetchContent_Declare(json URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz)
FetchContent_MakeAvailable(json)

target_link_libraries(agentlens_server PRIVATE httplib::httplib PUBLIC nlohmann_json::nlohmann_json PUBLIC agentlens_core)
target_link_libraries(agentlens_server PRIVATE agentlens_utils)

# Absolute path to the certs folder on whatever machine configures the build,
# so the server finds its cert/key no matter which directory it is started from.
target_compile_definitions(agentlens_server PRIVATE
    AGENTLENS_CERT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/certs"
    AGENTLENS_WEB_DIR="${CMAKE_SOURCE_DIR}/web")

add_executable(agentlens_server_tests
    tests/snapshot_test.cpp
    tests/rate_limit_test.cpp
    tests/repo_tree_test.cpp
    core/repo_tree.cpp
    logging/logging.cpp
    tests/drift_test.cpp
    tests/introductions_test.cpp
    tests/permission_history_test.cpp
    tests/code_evolution_test.cpp
    tests/references_test.cpp
    tests/topics_test.cpp
    ${snapshot_sources}
    ${analytics_sources})
target_link_libraries(agentlens_server_tests PRIVATE agentlens_core agentlens_utils GTest::gtest_main)
target_compile_options(agentlens_server_tests PRIVATE -Wall -Wextra -Wpedantic)
include(GoogleTest)
gtest_discover_tests(agentlens_server_tests)
