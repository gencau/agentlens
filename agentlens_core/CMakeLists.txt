cmake_minimum_required(VERSION 3.16)
project(agentlens CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(agentlens_core
    agent_configs/config_files.cpp
    traversal/read_files.cpp
    agent_configs/config_types.cpp
    json/parser.cpp
    analytics/structure.cpp)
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
    tests/structure_test.cpp)
target_link_libraries(agentlens_tests PRIVATE agentlens_core GTest::gtest_main)
include(GoogleTest)
gtest_discover_tests(agentlens_tests)

target_link_libraries(agentlens_core PUBLIC nlohmann_json::nlohmann_json)
