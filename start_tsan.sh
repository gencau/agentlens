#!/bin/bash

cmake -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-fsanitize=thread -g"
cmake --build build-tsan -j8
./build-tsan/agentlens_server/agentlens_server
