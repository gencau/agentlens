# Small helpers shared by the server (and the core, if it needs them).
add_library(agentlens_utils STATIC
    time_utils.cpp)

# Anyone linking agentlens_utils can #include "time_utils.h".
target_include_directories(agentlens_utils PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# C++17 for this library and for everything that links it.
target_compile_features(agentlens_utils PUBLIC cxx_std_17)
target_compile_options(agentlens_utils PRIVATE -Wall -Wextra -Wpedantic)

