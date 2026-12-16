#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Objective-Quartz - Copyright (C) 2026 The Objective-Quartz authors (see LICENSE)
# build the Objective-Quartz compiler (quaO) from C++ sources
set -e
cd "$(dirname "$0")"
g++ -std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter -DOQ_RUNTIME_PATH="\"$PWD/runtime/objq_runtime.hpp\"" src/main.cpp -o quaO
# "qua" is another name for quaO. Try a symlink first; if the filesystem does not support it, copy.
rm -f qua
ln -s quaO qua 2>/dev/null || cp quaO qua
echo "OK: ./quaO and ./qua are ready"
