#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
g++ -std=c++17 -O2 -Ithird_party/recoil tests/mock_test.cpp -ldl -o /tmp/korgai_mock_test
/tmp/korgai_mock_test
