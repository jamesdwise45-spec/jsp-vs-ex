#!/usr/bin/env bash
# Host test of jth::Hold (installer/port/jsp/jsp_thread_hold.h, FIX test16): the helper-thread register save / write-back must not race a thread that leaves
# its 1 ms wait. Windows only (real threads, SuspendThread). Needs a MinGW g++ (C++17), e.g. the install's toolchain\llvm-mingw\bin on PATH.
#   bash installer/tools/thread_hold_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
cxx=${CXX:-g++}; command -v "$cxx" >/dev/null || cxx=x86_64-w64-mingw32-g++
out=$(mktemp "${TMPDIR:-/tmp}/jsp_thread_hold_test.XXXXXX").exe
trap 'rm -f "$out"' EXIT
"$cxx" -std=c++17 -O1 -Wall -Wextra -Werror -o "$out" "$d/thread_hold_test.cpp" -lwinmm
"$out"
