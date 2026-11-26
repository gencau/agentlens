cmake_minimum_required(VERSION 3.16)
project(agentlens_server CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)


add_executable(agentlens_server main.cpp)
target_compile_options(agentlens_server PRIVATE -Wall -Wextra -Wpedantic)

# Dependencies
include(FetchContent)
FetchContent_Declare(cpp-httplib
    URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.67.0.zip)
FetchContent_MakeAvailable(cpp-httplib)

FetchContent_Declare(json URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz)
FetchContent_MakeAvailable(json)

target_link_libraries(agentlens_server PRIVATE httplib::httplib PUBLIC nlohmann_json::nlohmann_json)
