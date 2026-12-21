#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
# Run from the repository root on Linux. All replies are synthetic.
set -eu
mkdir -p build
cxx=${CXX:-c++}
"$cxx" -std=c++11 -Isrc tests/screen_rose.cpp src/rose.cpp -o build/test-screen-rose
build/test-screen-rose
