# Flow Ledger — HandmadeMath (`HMM_LinearCombineV4M4` / `HMM_MulM4`)

## 1. Repository Rules & Policy Audit (`rattlecage-pr` §1)

1. **Effective license (root & target file):** Root `LICENSE` is **CC0 1.0 Universal (`CC0-1.0`)**; `HandmadeMath.h` (lines 66–70) dedicates the file to the public domain. Zero copyleft files or optional GPL flags. `rattle-opt` is not subject to copyleft restrictions.
2. **AI policy:** None stated (no `CONTRIBUTING.md`, no PR template). AI disclosure will be included per `rattlecage-pr` §2.
3. **Issue-first / go-ahead rule:** None stated.
4. **Base branch & template:** `master` (`upstream/master` at `661fef04d0a6302a89813f29a4f384a2232c1910`); no PR template.
5. **Required tests & warning gates:** `test/Makefile` runs 11 configurations (`c99`, `c99_no_simd`, `c11`, `c17`, `cpp98`, `cpp98_no_simd`, `cpp03`, `cpp11`, `cpp14`, `cpp17`, `cpp20`) with `-g -Wall -Wextra -pthread -Wno-missing-braces -Wno-missing-field-initializers -Wfloat-equal`; GitHub Actions CI runs `make all` on Ubuntu/macOS and `run_test_msvc.bat` / `run_test_clang.bat` on Windows.
6. **Work in flight:** 0 open PRs. Recently merged: `#177` (fix warnings), `#175` (rework tests), `#169` (NEON support). Closed PR `#161` attempted to change `HMM_LinearCombineV4M4` argument order and was not merged — we preserve the exact signature and argument order.

## 2. Numerical Contract & Frozen Oracle

- **Regime:** **Regime C (`binary32`)**:
  - Exact algebraic equivalence over `ℚ`: `lc_tree_q ≡ lc_serial_q`, proved in `rattle_opt/opt/proofs/Lib.antt` via `@rattle_dsp_proofs//dsp_core`'s `dot_4way_eq_seq_q` (`b = 1`).
  - Forward rounding-error bounds via `@rattle_dsp_proofs//dsp_core`'s `Near` / `Estimate` (for finite inputs with `|v_k| ≤ s`, `|M_{r,k}| ≤ t`, `u = s·t`, `tiny ≤ u`, `4u ≤ huge`):
    - Upstream serial (`lc_serial32_near`): `Near (4u) (13 · ulp(binary32) · u)`
    - Balanced 2-way tree (`lc_tree32_near`): `Near (4u) (12 · ulp(binary32) · u)`
    - Balanced 2-way FMA (`lc_fma_tree32_near`): `Near (4u) (10 · ulp(binary32) · u)`
- **Frozen oracle digests (FNV-1a 64 over 1025 `LinearCombineV4M4` Vec4s + 256 `MulM4` Mat4s = 8196 floats, `test_rattle_ffi.c`):**
  - Unmodified upstream (`upstream/master` `661fef0`, `-ffp-contract=off`) & `rattle_base`: `0x24d8e98ef461fbe2` (**0 ULP** parity)
  - Balanced 2-way tree (`perf/linear-combine-v4m4-tree` `d09f505`, default SSE2 `-ffp-contract=off`) & `rattle_tree_opt`: `0xf55ccc7b1b65a583` (**0 ULP** parity)
  - Balanced 2-way FMA (`perf/linear-combine-v4m4-tree` `d09f505`, `-mfma`) & `rattle_fma_opt`: `0x3b243535d4d34f19` (**0 ULP** parity)
  - Scalar fallback (`-DHANDMADE_MATH_NO_SIMD -ffp-contract=off`) & `rattle_base`: `0x24d8e98ef461fbe2` (**0 ULP** parity)

## 3. Proved Rattle Crates & Verification Verdicts

- **Machine:** x86-64 Linux, AMD Ryzen 9 7900X3D 12-Core Processor (AVX2 + FMA + AVX-512), GCC 16.2.1, Clang 23.1.5, Bazel 8.4.2.
- **Reused `@rattle_dsp_proofs//dsp_core` primitives:** `mul32`, `add32`, `load_f32x8`, `store_f32x8`, `fir_mac_fma_f32x8`, `fir_mac_fma32`, `dot_4way_eq_seq_q`, `Near`/`Estimate`, `SimdLanes`, `Canon`.
- **Crates proved (`#![total]`, `proved = True`, 0 axioms):**
  - `@rattle_dsp_proofs//dsp_core:dsp_core_test` — **PASSED** (0 axioms)
  - `//base:handmademath_base_test` (`lc_scalar_serial`, `linear_combine_v4_m4_base`, `mul_m4_base`, `linear_combine_batch_base`, `mul_m4_batch_base`, `lc_serial32_near`, `lc_serial32_canon_near`) — **PASSED** (0 axioms)
  - `//opt:handmademath_opt_test` (`lc_f32x4_tree`, `lc_f32x4_fma`, `lc_f32x8_fma`, `linear_combine_v4_m4_tree_opt`, `linear_combine_v4_m4_fma_opt`, `mul_m4_tree_opt`, `mul_m4_fma_opt`, `linear_combine_batch_tree_opt`, `linear_combine_batch_fma_opt`, `mul_m4_batch_fma_opt`, `lc_tree_eq_serial_q`, `lc_tree32_near`, `lc_tree32_canon_near`, `lc_fma_tree32_near`, `lc_fma_tree32_canon_near`) — **PASSED** (0 axioms)
  - `//:handmademath_bridge` & `//:libhandmademath_rattle.so` — **BUILT** (`o3 = True, whole_program = True`)
- **`dup_scan.py --min 2 --extra rattle_opt`:** **0 duplicates** of `dsp_core`.
- **`objdump -d` audit (`libhandmademath_rattle.so`):** **0 `ud2` traps and 0 calls to `_panic`** in all `handmademath_*` kernels (only Rattle's standard stack-probe `jl <_overflow>` in FFI entry adapters and unreferenced `_overflow`/`_panic` stubs exist); verified `vmulps` / `vaddps` / FMA SIMD instructions.
- **Rattle planted-bug check:** Mutating `lc_f32x8_fma` final combine `s01 + s23` → `s01 + s01` in `rattle_opt/opt/src/lib.rt` caused `bazel test //opt:handmademath_opt_test` to fail proof checking (`expected known.fir_mac_fma_f32x8-s23, found known.fir_mac_fma_f32x8-s01`). Restored and re-verified `--nocache_test_results` green.

## 4. Optimization Triage & Native Backport (`perf/linear-combine-v4m4-tree`, `d09f505`)

- **Bucket A (backported to `HandmadeMath.h`):**
  1. Balanced 2-way SSE2 tree `(X*c0 + Y*c1) + (Z*c2 + W*c3)` under `HANDMADE_MATH__USE_SSE` (halves adder dependency depth from 3 serial adds to 2 tree levels; zero extra instructions).
  2. Hardware FMA balanced 2-way tree `_mm_add_ps(_mm_fmadd_ps(X, c0, Y*c1), _mm_fmadd_ps(Z, c2, W*c3))` under `#if defined(__FMA__) || (defined(_MSC_VER) && defined(__AVX2__))` (`HANDMADE_MATH__USE_FMA`, `<immintrin.h>`), matching NEON's existing `vfmaq_laneq_f32` path.
- **Bucket B (Rattle-only):**
  - 2-column / 2-vector `f32x8` AVX2 batching (`mul_m4_fma_opt`, `linear_combine_batch_fma_opt`, `mul_m4_batch_fma_opt`) and proof-discharged slice bounds checks; HandmadeMath's public API is single-value `HMM_Vec4` / `HMM_Mat4` (`static inline`), not batch slice APIs.
- **Native planted-bug check (`HandmadeMath.h` against HandmadeMath's own test suite):**
  - Corrupt SSE2 tree `Sum01 + Sum23` → `Sum01 + Sum01`: **CAUGHT** (`rc=1`, `75/92 tests passed, 247 failures`)
  - Corrupt FMA tree `Sum01 + Sum23` → `Sum01 + Sum01` (`-mfma`): **CAUGHT** (`rc=1`, `75/92 tests passed, 247 failures`)
  - Corrupt shuffle lane `Z` (`0xaa` → `0x55`): **CAUGHT** (`rc=1`, `76/92 tests passed, 163 failures`)

## 5. Two-Reference Compatibility & Accuracy Comparison

Corpus: `1025` Vec4s (`4100` floats, including cancellation `[1e6, -1e6, 1.0, 1e-3]`) and `256` Mat4 pairs (`4096` floats).
Independent reference: exact `double` (53-bit significand; exact for every 24-bit `float × float` product).

| Candidate | Workload | Total floats | Diffs vs upstream | Max ULP vs upstream | Closer to `double` ref | Farther from `double` ref | Max abs err (upstream → cand) | Worst element (upstream / cand / exact `double`) |
|---|---|---:|---:|---:|---:|---:|---|---|
| SSE2 tree (`default`) | `LinearCombineV4M4` | 4100 | 1259 | 1024 | 633 | 626 | `9.400e-01 → 9.400e-01` | idx 4: `-10260355` / `-10260355` / `-10260355.94` |
| SSE2 tree (`default`) | `MulM4` | 4096 | 1214 | 96 | 594 | 620 | `1.445e-03 → 1.445e-03` | idx 362: `21340.3477` / `21340.3477` / `21340.3462108` |
| FMA tree (`-mfma`) | `LinearCombineV4M4` | 4100 | 1631 | 1536 | 966 | 665 | `9.400e-01 → 1.743e-01` (5.4× better) | idx 5: `-5713650.5` / `-5713650` / `-5713650.17429` |
| FMA tree (`-mfma`) | `MulM4` | 4096 | 1663 | 352 | 970 | 693 | `1.445e-03 → 1.445e-03` | idx 362: `21340.3477` / `21340.3477` / `21340.3462108` |
| Scalar (`NO_SIMD`) | Both | 8196 | 0 | 0 | 0 | 0 | Unchanged | Exact 0 ULP |

## 6. Pinned CPU-0 Benchmarks (AMD Ryzen 9 7900X3D, `taskset -c 0`, 31 rounds interleaved A/B)

### Native Backport vs Unmodified Upstream (`ab_bench.c`, `-O3 -std=c11 -fno-fast-math`)

| Compiler & Flags | `LC_CHAIN` (`v=M*v`, ns) | `M4_PRE` (`M=P*M`, ns) | `M4_HIER` (`M=M*B[i]`, ns) | `LC_BATCH4096` (µs) | `M4_BATCH1024` (µs) |
|---|---|---|---|---|---|
| **GCC 16.2.1 `-O3` (default SSE2)** | `2.736 → 2.281` (**1.20×**) | `3.401 → 3.100` (**1.10×**) | `2.723 → 2.787` (`0.98×`) | `3.335 → 3.418` (`0.98×`) | `3.379 → 3.402` (`0.99×`) |
| **Clang 23.1.5 `-O3` (default SSE2)** | `2.738 → 2.258` (**1.21×**) | `3.444 → 3.109` (**1.11×**) | `2.716 → 2.886` (`0.94×`) | `3.596 → 3.589` (`1.00×`) | `3.497 → 3.561` (`0.98×`) |
| **GCC 16.2.1 `-O3 -mfma`** | `2.637 → 2.401` (**1.10×**) | `3.319 → 2.762` (**1.20×**) | `2.694 → 2.823` (`0.95×`) | `3.198 → 3.070` (**1.04×**) | `3.131 → 2.866` (**1.09×**) |
| **Clang 23.1.5 `-O3 -mfma`** | `2.811 → 2.449` (**1.15×**) | `4.943 → 4.290` (**1.15×**) | `4.606 → 4.226` (**1.09×**) | `3.037 → 2.817` (**1.08×**) | `2.645 → 2.389` (**1.11×**) |

Note on `M4_POST` (`M = M * B` with loop-invariant `B` / `M4_HIER` `M = M * B[i]`): because `M` is passed as `Right` of `HMM_LinearCombineV4M4` (the 4 matrix columns) while all 4 products fire simultaneously in the balanced tree, SSE2 and GCC-FMA see 1 extra live register / port contention (`0.94×–0.98×` on varying `B[i]`, `0.81×–0.98×` on synthetic constant-`B` LICM hoisting), whereas Clang `-mfma` improves (`1.09×`). Every `HMM_LinearCombineV4M4` chain, pre-multiply `HMM_MulM4` chain, and FMA batch throughput workload improves (`1.04×–1.21×`).

### Rattle FFI Reference Ceiling (`bench_rattle_ffi.c`, GCC 16.2.1 `-O3 -mfma`, 25 rounds)

- `LC_BATCH4096` (µs): `rattle_base` `11.191` → `rattle_tree_opt` `2.955` (**3.79×** over `rattle_base`), `rattle_fma_opt` `3.977` (**2.81×** over `rattle_base`).
- `M4_BATCH1024` (µs): `rattle_base` `8.999` → `rattle_fma_opt` `4.662` (**1.93×** over `rattle_base`).

## 7. Complete Cost & Multi-Target Verification Matrix

- **Linked code size (`size` on minimal `cost_probe.c` linked with GCC 16.2.1 `-O3 -std=c11`):**
  - Default SSE2: `.text` `2566 B → 2566 B` (**+0 B**), `.data` `600 B → 600 B`, `.bss` `8 B → 8 B`
  - `-mfma`: `.text` `2352 B → 2331 B` (**-21 B smaller**), `.data` `600 B → 600 B`, `.bss` `8 B → 8 B`
- **Runtime helpers (`nm -u` diff):** **0 new external symbols** (identical in both SSE2 and `-mfma`).
- **Stack frames (`gcc -O3 -fstack-usage`):**
  - Default SSE2: `probe_lc` `80 B → 80 B`, `probe_mul` `8 B → 8 B` (**+0 B**)
  - `-mfma`: `probe_lc` `128 B → 128 B`, `probe_mul` `8 B → 8 B` (**+0 B**)
- **Maintenance diff (`perf/linear-combine-v4m4-tree` vs `upstream/master`):**
  - `HandmadeMath.h`: `+17 / -4` lines (1 internal macro `HANDMADE_MATH__USE_FMA`, 1 conditional `#include <immintrin.h>`, balanced tree + FMA branches inside `HMM_LinearCombineV4M4`).
  - `test/categories/Multiplication.h`: `+63` lines (2 dense accuracy tests: `LinearCombineV4M4Accuracy`, `Mat4Mat4Accuracy`).
- **Verification matrix:**
  - x86-64 Linux GCC 16.2.1 (all 11 Makefile configs × SSE2 & `-mfma`, `-Werror -Wfloat-equal`): **run — 22/22 PASS**
  - x86-64 Linux Clang 23.1.5 (all 11 Makefile configs × SSE2 & `-mfma`, `-Werror -Wfloat-equal`): **run — 22/22 PASS**
  - x86-64 Linux ASan+UBSan (GCC & Clang × SSE2, `-mfma`, `NO_SIMD`): **run — 6/6 PASS**
  - ARM64 Linux (`zig cc -target aarch64-linux-musl -O3`, default & `-ffp-contract=off`, `qemu-aarch64-static`): **run (emulated correctness only, no timing claims) — 2/2 PASS (91/91 tests, 127/127 coverage)**
  - WebAssembly (`zig cc -target wasm32-wasi -O3`): **compiled only — PASS**
  - Windows MSVC / macOS Apple Silicon: **not tested locally** (NEON & scalar paths untouched; MSVC `/arch:AVX2` FMA guarded by `defined(_MSC_VER) && defined(__AVX2__)`).
