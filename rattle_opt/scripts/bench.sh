#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
RATTLE_OPT="$REPO_ROOT/rattle_opt"
TOPIC_BRANCH="${1:-perf/linear-combine-v4m4-tree}"
BUILD_DIR="$RATTLE_OPT/build/bench"
DISK_CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"
RATTLE_DSP="${RATTLE_DSP:-/home/offlineartisan/rattle}"
BAZEL_EXTRA=()
if [ -d /usr/lib/jvm/java-27-openjdk ]; then
  BAZEL_EXTRA+=(--repo_env=JAVA_HOME=/usr/lib/jvm/java-27-openjdk)
fi

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR/inc_cand"

git -C "$REPO_ROOT" show "${TOPIC_BRANCH}:HandmadeMath.h" > "$BUILD_DIR/inc_cand/HandmadeMath.h"

(
  cd "$RATTLE_OPT"
  bazel build --disk_cache="$DISK_CACHE" "${BAZEL_EXTRA[@]}" \
    --override_module=rattle="$RATTLE_DSP/rattle" \
    --override_module=rattle_dsp_proofs="$RATTLE_DSP/proofs" \
    //:libhandmademath_rattle.so
)
cp -f "$RATTLE_OPT/bazel-bin/libhandmademath_rattle.so" "$BUILD_DIR/"

echo "=== CPU & Compiler Identity ==="
lscpu | grep -E "Model name" || true
gcc --version | head -n 1
clang --version | head -n 1

echo "=== Pinned CPU-0 Interleaved A/B Benchmarks (31 rounds, upstream vs ${TOPIC_BRANCH}) ==="
for cc in gcc clang; do
  for extra in "" "-mfma"; do
    tag="${cc}_${extra:-sse2}"
    echo "--- $cc -O3 ${extra:-"(default SSE2)"} ---"
    "$cc" -O3 $extra -std=c11 -fno-fast-math -I"$BUILD_DIR/inc_cand" \
      "$RATTLE_OPT/harness/ab_bench.c" -lm -o "$BUILD_DIR/ab_$tag"
    taskset -c 0 "$BUILD_DIR/ab_$tag"
  done
done

echo "=== Pinned CPU-0 Rattle FFI Reference Ceiling (gcc -O3 -mfma) ==="
gcc -O3 -mfma -std=c11 -fno-fast-math -I"$BUILD_DIR/inc_cand" -I"$RATTLE_OPT/include" \
  "$RATTLE_OPT/harness/bench_rattle_ffi.c" \
  -L"$BUILD_DIR" -Wl,-rpath,"$BUILD_DIR" -lhandmademath_rattle -lm \
  -o "$BUILD_DIR/bench_rattle_ffi"
taskset -c 0 "$BUILD_DIR/bench_rattle_ffi"
