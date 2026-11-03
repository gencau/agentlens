cmake_minimum_required(VERSION 3.16)
project(agentlens CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(agentlens main.cpp
    agent_configs/config_files.cpp
    agent_configs/config_files.h
    traversal/read_files.cpp
    traversal/read_files.h)
target_compile_options(agentlens PRIVATE -Wall -Wextra -Wpedantic)