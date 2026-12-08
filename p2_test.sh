#!/usr/bin/env bash
set -euo pipefail

source_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
build_dir="${1:-$source_dir/build}"

cmake -S "$source_dir" -B "$build_dir"
cmake --build "$build_dir" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}" --target \
  b_plus_tree_insert_test b_plus_tree_delete_test b_plus_tree_concurrent_test b_plus_tree_iterator_test

# 现有 P2 用例共用 test.db 和 test.log，必须串行运行。
ctest --test-dir "$build_dir" --parallel 1 --no-tests=error --output-on-failure \
  -R '^BPlusTree(Tests|ConcurrentTest|ConcurrentTestC1|IteratorTest)\.'
