#!/usr/bin/env bash
# 在 macOS / Linux 上编译并运行核心逻辑仿真测试（不需要 ESP-IDF）
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/.sim-build"
mkdir -p "$BUILD"

CJSON_DIR="$ROOT/components/voice_memory/third_party/cjson"
SRC="$ROOT/components/voice_memory/src"

cc -std=c99 -O2 -c "$CJSON_DIR/cJSON.c" -o "$BUILD/cJSON.o"

clang++ -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter \
  -I"$ROOT/components/voice_memory/include" \
  -I"$CJSON_DIR" \
  -I"$ROOT/sim" \
  "$ROOT/sim/test_main.cpp" \
  "$SRC/vm_json.cpp" \
  "$SRC/vm_time.cpp" \
  "$SRC/vm_util.cpp" \
  "$SRC/vm_storage.cpp" \
  "$SRC/vm_rrule.cpp" \
  "$SRC/vm_todo.cpp" \
  "$SRC/vm_idea.cpp" \
  "$SRC/vm_knowledge.cpp" \
  "$SRC/vm_service.cpp" \
  "$BUILD/cJSON.o" \
  -o "$BUILD/vm_tests"

"$BUILD/vm_tests"
