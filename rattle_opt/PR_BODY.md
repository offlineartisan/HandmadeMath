> **AI disclosure:** AI agents wrote this patch, its tests and this description, working under my direction.

On x86-64, chained `HMM_LinearCombineV4M4` calls run 1.20x to 1.21x faster in default SSE2 builds. Builds with `-mfma` cut latency by up to 1.20x and raise batch throughput by 1.04x to 1.11x.

## What users get

Measurements ran on an AMD Ryzen 9 7900X3D on x86-64 Linux. Each benchmark pinned to CPU 0 (`taskset -c 0`) and took the median of 31 interleaved rounds after 6 warm-ups with `-O3 -std=c11 -fno-fast-math`.

| Compiler & Flags | `HMM_LinearCombineV4M4` chain (`v = M * v`, ns/call) | `HMM_MulM4` pre-multiply chain (`M = P * M`, ns/call) | `HMM_MulM4` varying-RHS chain (`M = M * B[i]`, ns/call) | `HMM_LinearCombineV4M4` batch (4096 Vec4s, us) | `HMM_MulM4` batch (1024 Mat4s, us) |
|---|---|---|---|---|---|
| GCC 16.2.1 `-O3` (default SSE2) | `2.736 -> 2.281` (**1.20x**) | `3.401 -> 3.100` (**1.10x**) | `2.723 -> 2.787` (`0.98x`) | `3.335 -> 3.418` (`0.98x`) | `3.379 -> 3.402` (`0.99x`) |
| Clang 23.1.5 `-O3` (default SSE2) | `2.738 -> 2.258` (**1.21x**) | `3.444 -> 3.109` (**1.11x**) | `2.716 -> 2.886` (`0.94x`) | `3.596 -> 3.589` (`1.00x`) | `3.497 -> 3.561` (`0.98x`) |
| GCC 16.2.1 `-O3 -mfma` | `2.637 -> 2.401` (**1.10x**) | `3.319 -> 2.762` (**1.20x**) | `2.694 -> 2.823` (`0.95x`) | `3.198 -> 3.070` (**1.04x**) | `3.131 -> 2.866` (**1.09x**) |
| Clang 23.1.5 `-O3 -mfma` | `2.811 -> 2.449` (**1.15x**) | `4.943 -> 4.290` (**1.15x**) | `4.606 -> 4.226` (**1.09x**) | `3.037 -> 2.817` (**1.08x**) | `2.645 -> 2.389` (**1.11x**) |

- **Default SSE2 builds:** The 4-term sum changes from serial `(((t0 + t1) + t2) + t3)` to `(t0 + t1) + (t2 + t3)`. That cuts the adder chain from 3 dependent steps to 2 with the same instruction count (4 shuffles, 4 muls, 3 adds). Latency-bound `HMM_LinearCombineV4M4` and pre-multiply `HMM_MulM4` chains speed up by 1.10x to 1.21x. Throughput-bound SSE2 batches stay flat (`0.98x` to `1.00x`). Post-multiply `M = M * B` chains slow slightly (`0.94x` to `0.98x` with varying `B`, or `0.81x` under Clang SSE2 with loop-invariant `B` from one extra spilled broadcast register).
- **FMA builds (`-mfma`, `-march=native`, or MSVC `/arch:AVX2`):** Using `_mm_fmadd_ps` in the same 2-way tree cuts arithmetic ops from 7 (`4 mul + 3 add`) to 5 (`2 mul + 2 fmadd + 1 add`). Clang `-mfma` wins on all five workloads (`1.08x` to `1.15x`). GCC `-mfma` wins on four of five (`1.04x` to `1.20x`).
- **Who sees no change:** ARM64 NEON builds already use `vmulq_laneq_f32` and `vfmaq_laneq_f32` and stay untouched. Scalar `HANDMADE_MATH_NO_SIMD` and WebAssembly builds also stay untouched.
- **Complete cost (minimal linked test binary, GCC 16.2.1 `-O3 -std=c11`):**
  - Linked `.text` size stays `2566 B` (`+0 B`) in default SSE2 and shrinks from `2352 B` to `2331 B` (`-21 B`) with `-mfma`.
  - Stack frames (`-fstack-usage`) stay unchanged at `80 B` (SSE2) and `128 B` (FMA) for non-inlined `HMM_LinearCombineV4M4`, and `8 B` for `HMM_MulM4`.
  - External runtime helpers (`nm -u`) add `0` symbols.
  - The diff adds `+17 / -4` lines in `HandmadeMath.h` and `+63` lines of tests in `test/categories/Multiplication.h`.

## What changed

- `HandmadeMath.h`:
  - Define internal `HANDMADE_MATH__USE_FMA` and include `<immintrin.h>` under `HANDMADE_MATH__USE_SSE` when `__FMA__` (or MSVC `__AVX2__`) is set.
  - Rewrite the `#ifdef HANDMADE_MATH__USE_SSE` path of `HMM_LinearCombineV4M4` as a balanced 2-way tree (`Sum01 + Sum23`). Use `_mm_fmadd_ps` when `HANDMADE_MATH__USE_FMA` is set.
  - Callers that reach this code: `HMM_LinearCombineV4M4`, `HMM_MulM4` (4 calls per multiply), `HMM_MulM4V4`, C11 `_Generic` `HMM_Mul`, and C++ `operator*`.
- `test/categories/Multiplication.h`:
  - Add `LinearCombineV4M4Accuracy` and `Mat4Mat4Accuracy`. Both tests check dense fractional inputs against exact `double` sums across all C and C++ standards.

## Testing

- **Two-reference comparison (4100 `HMM_LinearCombineV4M4` outputs and 4096 `HMM_MulM4` outputs, including `[1e6, -1e6, 1.0, 1e-3]` cancellation, against exact `double`):**
  - Reassociating FP32 addition and fusing FMA changes rounding-level bits on non-exact inputs.
  - Default SSE2 tree vs previous serial SSE (`-ffp-contract=off`): `1259/4100` `LinearCombineV4M4` outputs differed (max 1024 ULP on cancellation, `633` closer to `double` vs `626` farther, max abs error unchanged at `9.400e-01`). For `MulM4`, `1214/4096` outputs differed (max 96 ULP, `594` closer vs `620` farther, max abs error unchanged at `1.445e-03`).
  - `-mfma` tree vs previous serial SSE: `1631/4100` `LinearCombineV4M4` outputs differed (max 1536 ULP on cancellation, `966` closer vs `665` farther, worst abs error dropped 5.4x from `9.400e-01` to `1.743e-01`). For `MulM4`, `1663/4096` outputs differed (max 352 ULP, `970` closer vs `693` farther, max abs error `1.445e-03`).
  - `HANDMADE_MATH_NO_SIMD` scalar path: `0/8196` outputs differed.
- **Targets and suites:**
  - x86-64 Linux, GCC 16.2.1 and Clang 23.1.5, all 11 `test/Makefile` targets (C99 to C++20, with and without SIMD) in default SSE2 and `-mfma` under `-Werror -Wall -Wextra -Wfloat-equal`: **run** (`44/44` suites passed, 0 failures, 127 C and 286 C++ coverage cases passed).
  - x86-64 Linux, GCC 16.2.1 and Clang 23.1.5 with `-fsanitize=address,undefined` across SSE2, `-mfma`, and `HANDMADE_MATH_NO_SIMD`: **run** (`6/6` passed).
  - ARM64 Linux (`zig cc -target aarch64-linux-musl -O3`, default contraction and `-ffp-contract=off`, via `qemu-aarch64-static`): **run** for correctness only (`91/91` tests and `127/127` coverage cases passed). No ARM speed is claimed.
  - WebAssembly (`zig cc -target wasm32-wasi -O3`): **compiled only**.
  - Windows MSVC and macOS Apple Silicon: **not tested**.
- **Rerun commands:**
  - `make -C test all`
  - `make -C test all CC=clang CXX=clang++ CXXFLAGS="-g -mfma -Wall -Wextra -Werror -pthread -Wno-missing-braces -Wno-missing-field-initializers -Wfloat-equal"`

## Proof

> **Proof scope:** the proofs cover our separate Rattle kernels, not this patch.

- **Separate Rattle crates:** `handmademath_base` (serial `lc_serial32`) and `handmademath_opt` (balanced tree `lc_tree32` and FMA `lc_fma_tree32` on `f32x4` and `f32x8`), reusing shared `dsp_core` primitives and lemmas.
- **Properties proved (0 axioms):**
  - Exact rational equivalence over `Q`: `lc_tree_q == lc_serial_q` via `dot_4way_eq_seq_q`.
  - Forward rounding-error bounds for finite binary32 inputs (`|v_k| <= s`, `|M_{r,k}| <= t`, `u = s * t`): `<= 13 * ulp * u` (serial), `<= 12 * ulp * u` (balanced tree), and `<= 10 * ulp * u` (balanced FMA tree).
  - Exact per-lane functional postconditions for all `f32x4` and `f32x8` kernels, with `0` `ud2` traps in our exported kernels.
- **Verification command:** `bazel test @rattle_dsp_proofs//dsp_core:dsp_core_test //base/... //opt/...`. The separate `rattle-opt` branch is kept local and has not been pushed.
