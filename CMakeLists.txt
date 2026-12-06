cmake_minimum_required(VERSION 3.16)
project(agentlens CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Lets `ctest --test-dir build` find the tests registered in subdirectories.
enable_testing()

add_subdirectory(utils)
add_subdirectory(agentlens_core)
add_subdirectory(agentlens_server)

