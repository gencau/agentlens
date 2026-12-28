#!/bin/bash

node --test web/tests/*.test.cjs

cmake --build build
./build/agentlens_core/agentlens_tests
./build/agentlens_server/agentlens_server_tests
