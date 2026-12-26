#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
RATTLE_OPT="$REPO_ROOT/rattle_opt"
TOPIC_BRANCH="${1:-perf/linear-combine-v4m4-tree}"
BUILD_DIR="$RATTLE_OPT/build/check"
DISK_CACHE="${RATTLE_BAZEL_DISK_CACHE:-$HOME/.cache/rattle-bazel-disk-cache}"
RATTLE_DSP="${RATTLE_DSP:-${RATTLE_DSP:-$HOME/rattle}}"
BAZEL_EXTRA=()
if [ -d /usr/lib/jvm/java-27-openjdk ]; then
  BAZEL_EXTRA+=(--repo_env=JAVA_HOME=/usr/lib/jvm/java-27-openjdk)
fi

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR/topic_export" "$BUILD_DIR/inc_base"

echo "=== 1. Rattle proofs & bridge build (0 axioms) ==="
(
  cd "$RATTLE_OPT"
  bazel test --disk_cache="$DISK_CACHE" "${BAZEL_EXTRA[@]}" \
    --override_module=rattle="$RATTLE_DSP/rattle" \
    --override_module=rattle_dsp_proofs="$RATTLE_DSP/proofs" \
    @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/...
  bazel build --disk_cache="$DISK_CACHE" "${BAZEL_EXTRA[@]}" \
    --override_module=rattle="$RATTLE_DSP/rattle" \
    --override_module=rattle_dsp_proofs="$RATTLE_DSP/proofs" \
    //:handmademath_bridge //:libhandmademath_rattle.so
)
cp -f "$RATTLE_OPT/bazel-bin/libhandmademath_rattle.so" "$BUILD_DIR/"

echo "=== 2. Axiom & dsp_core duplicate audit ==="
if grep -rnE "axiom|unproved|proved\s*=\s*False" \
    "$RATTLE_OPT/base" "$RATTLE_OPT/opt" "$RATTLE_OPT/src" "$RATTLE_OPT/proofs" "$RATTLE_OPT/BUILD.bazel"; then
  echo "FAIL: axiom or unproved marker found!" >&2
  exit 1
fi
DUP_OUT="$(python3 "$RATTLE_DSP/docs/dsp/tools/dup_scan.py" --min 2 --extra "$RATTLE_OPT")"
echo "$DUP_OUT"
if echo "$DUP_OUT" | grep -q "DUPLICATE OF dsp_core"; then
  echo "FAIL: duplicate of dsp_core found!" >&2
  exit 1
fi

echo "=== 3. objdump ud2/trap audit on libhandmademath_rattle.so ==="
UD2_IN_KERNELS="$(objdump -d "$BUILD_DIR/libhandmademath_rattle.so" | awk '/<.*handmademath_/{p=1} /^$/{p=0} p && /\tud2|<_panic>/' | wc -l)"
echo "ud2_or_trap_in_handmademath_kernels=$UD2_IN_KERNELS"
if [ "$UD2_IN_KERNELS" -ne 0 ]; then
  echo "FAIL: unexpected ud2/trap in handmademath kernels" >&2
  exit 1
fi

echo "=== 4. Zero-rattle leakage check on ${TOPIC_BRANCH} ==="
if git -C "$REPO_ROOT" ls-tree -r --name-only "$TOPIC_BRANCH" | grep -iE "rattle|bazel|\.rt$|\.antt$"; then
  echo "FAIL: rattle artifacts leaked onto ${TOPIC_BRANCH}!" >&2
  exit 1
fi
echo "Zero rattle leakage on ${TOPIC_BRANCH}."

echo "=== 5. Export ${TOPIC_BRANCH} & run direct C FFI parity ==="
git -C "$REPO_ROOT" archive "$TOPIC_BRANCH" | tar -x -C "$BUILD_DIR/topic_export"
git -C "$REPO_ROOT" show upstream/master:HandmadeMath.h > "$BUILD_DIR/inc_base/HandmadeMath.h"

gcc -O3 -std=c11 -fno-fast-math -ffp-contract=off -Wall -Wextra \
  -I"$BUILD_DIR/inc_base" -I"$RATTLE_OPT/include" "$RATTLE_OPT/harness/test_rattle_ffi.c" \
  -L"$BUILD_DIR" -Wl,-rpath,"$BUILD_DIR" -lhandmademath_rattle -lm -o "$BUILD_DIR/ffi_up"
"$BUILD_DIR/ffi_up" | grep -E "max_ulp|PASS"

gcc -O3 -std=c11 -fno-fast-math -ffp-contract=off -DEXPECT_C_MATCHES_TREE -Wall -Wextra \
  -I"$BUILD_DIR/topic_export" -I"$RATTLE_OPT/include" "$RATTLE_OPT/harness/test_rattle_ffi.c" \
  -L"$BUILD_DIR" -Wl,-rpath,"$BUILD_DIR" -lhandmademath_rattle -lm -o "$BUILD_DIR/ffi_tree"
"$BUILD_DIR/ffi_tree" | grep -E "max_ulp|PASS"

gcc -O3 -mfma -std=c11 -fno-fast-math -DEXPECT_C_MATCHES_FMA -Wall -Wextra \
  -I"$BUILD_DIR/topic_export" -I"$RATTLE_OPT/include" "$RATTLE_OPT/harness/test_rattle_ffi.c" \
  -L"$BUILD_DIR" -Wl,-rpath,"$BUILD_DIR" -lhandmademath_rattle -lm -o "$BUILD_DIR/ffi_fma"
"$BUILD_DIR/ffi_fma" | grep -E "max_ulp|PASS"

gcc -O3 -std=c11 -fno-fast-math -ffp-contract=off -DHANDMADE_MATH_NO_SIMD -Wall -Wextra \
  -I"$BUILD_DIR/topic_export" -I"$RATTLE_OPT/include" "$RATTLE_OPT/harness/test_rattle_ffi.c" \
  -L"$BUILD_DIR" -Wl,-rpath,"$BUILD_DIR" -lhandmademath_rattle -lm -o "$BUILD_DIR/ffi_scalar"
"$BUILD_DIR/ffi_scalar" | grep -E "max_ulp|PASS"

echo "=== 6. Upstream 11-config test suite (GCC & Clang, SSE2 & -mfma, -Werror) ==="
for cc_pair in "gcc:g++" "clang:clang++"; do
  CC_BIN="${cc_pair%%:*}"
  CXX_BIN="${cc_pair##*:}"
  for extra in "" "-mfma"; do
    make -C "$BUILD_DIR/topic_export/test" clean >/dev/null
    make -C "$BUILD_DIR/topic_export/test" all CC="$CC_BIN" CXX="$CXX_BIN" \
      CXXFLAGS="-g $extra -Wall -Wextra -Werror -pthread -Wno-missing-braces -Wno-missing-field-initializers -Wfloat-equal" \
      | grep -E "tests passed overall|coverage cases tested" | tail -n 2
  done
done

echo "=== 7. ASan + UBSan (GCC & Clang, SSE2 / -mfma / NO_SIMD) ==="
for cc in gcc clang; do
  for extra in "" "-mfma" "-DHANDMADE_MATH_NO_SIMD"; do
    "$cc" -O1 -g -std=c11 -fsanitize=address,undefined -fno-omit-frame-pointer \
      -Wall -Wextra -Werror -Wno-missing-braces -Wno-missing-field-initializers -Wfloat-equal \
      $extra "$BUILD_DIR/topic_export/test/HandmadeMath.c" "$BUILD_DIR/topic_export/test/hmm_test.c" \
      -lm -o "$BUILD_DIR/test_san"
    "$BUILD_DIR/test_san" | tail -n 1
  done
done

echo "=== 8. Cross-arch: aarch64 (zig cc + qemu-aarch64-static) & wasm32-wasi ==="
for extra in "" "-ffp-contract=off"; do
  zig cc -target aarch64-linux-musl -O3 -std=c11 -fno-fast-math $extra \
    -Wall -Wextra -Wno-missing-braces -Wno-missing-field-initializers -Wfloat-equal \
    "$BUILD_DIR/topic_export/test/HandmadeMath.c" "$BUILD_DIR/topic_export/test/hmm_test.c" \
    -lm -o "$BUILD_DIR/hmm_arm64"
  qemu-aarch64-static "$BUILD_DIR/hmm_arm64" | tail -n 1
done

cat > "$BUILD_DIR/wasm_probe.c" << 'EOF'
#include "HandmadeMath.h"
HMM_Vec4 f(HMM_Vec4 v, HMM_Mat4 m) { return HMM_LinearCombineV4M4(v, m); }
EOF
zig cc -target wasm32-wasi -O3 -std=c11 -fno-fast-math -I"$BUILD_DIR/topic_export" \
  -c "$BUILD_DIR/wasm_probe.c" -o "$BUILD_DIR/wasm_probe.o"

(cd "$RATTLE_OPT" && bazel shutdown)
rm -rf "$BUILD_DIR"
echo "ALL_CHECKS_PASSED"
