# Small helpers shared by the core and the server.
add_library(agentlens_utils STATIC
    time_utils.cpp
    string_utils.cpp)

# Anyone linking agentlens_utils can #include "time_utils.h".
target_include_directories(agentlens_utils PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# C++17 for this library and for everything that links it.
target_compile_features(agentlens_utils PUBLIC cxx_std_17)
target_compile_options(agentlens_utils PRIVATE -Wall -Wextra -Wpedantic)

# Tests. The same googletest as the core's: the first FetchContent_Declare of a name wins,
# and the later one in agentlens_core reuses it.
include(FetchContent)
FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip)
FetchContent_MakeAvailable(googletest)

add_executable(agentlens_utils_tests
    tests/string_utils_test.cpp)
target_link_libraries(agentlens_utils_tests PRIVATE agentlens_utils GTest::gtest_main)
target_compile_options(agentlens_utils_tests PRIVATE -Wall -Wextra -Wpedantic)
include(GoogleTest)
gtest_discover_tests(agentlens_utils_tests)
