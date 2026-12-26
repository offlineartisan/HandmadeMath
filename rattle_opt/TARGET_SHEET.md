# Target Sheet — HandmadeMath (`HMM_LinearCombineV4M4` / `HMM_MulM4`)

## 1. Repository & Upstream Policy

- **Upstream URL:** `https://github.com/HandmadeMath/HandmadeMath`
- **Fork URL:** `https://github.com/offlineartisan/HandmadeMath`
- **Base / integration branch:** `master` (`upstream/master` pinned at `661fef04d0a6302a89813f29a4f384a2232c1910`)
- **License (root & target file):**
  - Root `LICENSE`: **CC0 1.0 Universal** (`CC0-1.0`).
  - `HandmadeMath.h` header comment (lines 66–70): *"This software is in the public domain. Where that dedication is not recognized, you are granted a perpetual, irrevocable license to copy, distribute, and modify this file as you see fit."*
  - Copyleft flags / optional GPL dependencies: **None.** Public domain / permissive; no copyleft boundary restrictions apply to `rattle-opt`.
- **AI policy:** None stated (no `CONTRIBUTING.md`, no `.github/PULL_REQUEST_TEMPLATE.md`). Full AI disclosure will still be included per `rattlecage-pr` §2.
- **Issue-first policy:** None stated.
- **Formatter & coding conventions:**
  - No `clang-format` config; match surrounding `HandmadeMath.h` style: 4-space indentation, Allman braces, PascalCase local variables (`Result`, `Left`, `Right`), `HMM_` public prefix, `HANDMADE_MATH__USE_*` internal macros, `COVERAGE(...)` / `ASSERT_COVERED(...)` instrumentation macros, C99 and C++98 compatibility across the header.
- **Compiler warning gates (`test/Makefile` & `.github/workflows/ci.yml`):**
  - `CXXFLAGS += -g -Wall -Wextra -pthread -Wno-missing-braces -Wno-missing-field-initializers -Wfloat-equal`
  - `HandmadeMath.h` guards `-Wfloat-equal`, `-Wmissing-braces` (and Clang `-Wgnu-anonymous-struct`, `-Wnested-anon-types`, `-Wmissing-field-initializers`) via `#pragma GCC diagnostic push/ignored/pop`.
  - All 11 `test/Makefile` configurations (`c99`, `c99_no_simd`, `c11`, `c17`, `cpp98`, `cpp98_no_simd`, `cpp03`, `cpp11`, `cpp14`, `cpp17`, `cpp20`) must compile with zero warnings and pass 100% of test cases and coverage checks.
- **Work in flight (`gh pr list --repo HandmadeMath/HandmadeMath --state all --limit 15`):**
  - **0 open PRs.**
  - Recently merged: `#177` (*fix warnings*, 2026-03-17), `#175` (*Rework tests*, 2025-02-24), `#172` (*Remove trailing whitespace*, 2024-05-28), `#171` (*Ignore missing braces warning*, 2024-05-28), `#169` (*Neon support*, 2023-12-16).
  - Closed without merge: `#161` (*Fix the naming and order of arguments of HMM_LinearCombineV4M4*). **Constraint:** keep `HMM_LinearCombineV4M4(HMM_Vec4 Left, HMM_Mat4 Right)` signature and argument order unchanged.

## 2. Intended Execution Environments & Build Matrix

| Target / Preset | Hot-Path Backend | Compiler / Arch | Default FP Contraction | Stack Constraints | Verification Method |
|---|---|---|---|---|---|
| Linux x86-64 default (SSE2) | `HANDMADE_MATH__USE_SSE` (balanced 2-way tree) | GCC 16.2.1 & Clang 23.1.5, `-O3` (SSE2) | GCC: `-ffp-contract=fast` (no FMA without `-mfma`); Clang: `on` (no FMA without `-mfma`) | Header `static inline`, 0 B expected | **Native (run)** |
| Linux x86-64 FMA (`-mfma`) | `HANDMADE_MATH__USE_SSE` + `__FMA__` (balanced 2-way `_mm_fmadd_ps`) | GCC 16.2.1 & Clang 23.1.5, `-O3 -mfma` | Explicit `_mm_fmadd_ps` intrinsic | Header `static inline`, 0 B expected | **Native (run)** |
| Linux x86-64 no-SIMD | Scalar fallback (`HANDMADE_MATH_NO_SIMD`) | GCC 16.2.1 & Clang 23.1.5, `-DHANDMADE_MATH_NO_SIMD` | Default (`-ffp-contract=off` tested too) | Header `static inline`, 0 B expected | **Native (run)** |
| Linux x86-64 Sanitizers | SSE2 / `-mfma` / no-SIMD | GCC & Clang `-fsanitize=address,undefined` | Default | N/A | **Native (run)** |
| Linux ARM64 (NEON) | `HANDMADE_MATH__USE_NEON` (`vmulq_laneq_f32` + `vfmaq_laneq_f32`, unchanged) | `zig cc -target aarch64-linux-musl -O3` (default & `-ffp-contract=off`) | Default ON (`fmadd`), also checked with `off` | Header `static inline` | **Emulated (`qemu-aarch64-static`, correctness only)** |
| WebAssembly (`wasm32-wasi`) | Scalar fallback (no SSE/NEON) | `zig cc -target wasm32-wasi -O3` | Default | WASM linear stack | **Compiled only** |
| Windows x64 (MSVC / clang-cl) | `HANDMADE_MATH__USE_SSE` (+ `__AVX2__` FMA if enabled) | MSVC `cl` / `clang-cl` | MSVC `/fp:precise` | Header `static inline` | **Not tested** (CI runs `run_test_msvc.bat` / `run_test_clang.bat`) |
| macOS Apple Silicon | `HANDMADE_MATH__USE_NEON` (unchanged) | Apple Clang arm64 | Default ON | Header `static inline` | **Not tested** (no linked Mac hardware in subagent run) |

## 3. Configuration Options

| Option | Default | Effect on output | Effect on speed or memory | Upstream tests that build it |
|---|---|---|---|---|
| `HANDMADE_MATH_NO_SIMD` | Unset (SIMD auto-detected via `__SSE__` / `_M_AMD64` / `__ARM_NEON`) | Selects scalar fallback path | Disables SSE/NEON intrinsics | `c99_no_simd`, `cpp98_no_simd`, Windows `*_no_simd` |
| `HANDMADE_MATH_NO_SSE` | Unset (deprecated alias) | Emits `#warning`, defines `HANDMADE_MATH_NO_SIMD` | Same as `HANDMADE_MATH_NO_SIMD` | None directly |
| `__FMA__` (compiler ISA macro, e.g. `-mfma`, `-march=native`, or MSVC `_MSC_VER && __AVX2__`) | Unset on baseline x86-64; set when targeting FMA3 | Uses hardware single-rounding `_mm_fmadd_ps` (matching NEON `vfmaq_laneq_f32`) | Reduces arithmetic ops (5 vs 7) and rounds (1 per FMA) | Opt-in compiler flag |
| `HANDMADE_MATH_USE_RADIANS` / `_DEGREES` / `_TURNS` | `HANDMADE_MATH_USE_RADIANS` | Angle unit scaling | None on `HMM_LinearCombineV4M4` | Default (`RADIANS`) |
| `HANDMADE_MATH_PROVIDE_MATH_FUNCTIONS` | Unset | Custom trig/sqrt functions | None on `HMM_LinearCombineV4M4` | Default |

**Default configuration (tested and benchmarked first):** x86-64 GCC 16.2.1 and Clang 23.1.5 with default SSE2 (`HANDMADE_MATH__USE_SSE=1`, `__FMA__` unset), followed by `-mfma` (`__FMA__` set) and `HANDMADE_MATH_NO_SIMD`.

## 4. Shipped-Build Impact Truth Table

| Target / Build | Executes modified `HMM_LinearCombineV4M4`? | Callers reaching it | Notes |
|---|---|---|---|
| x86-64 default SSE2 (`HANDMADE_MATH__USE_SSE=1`, no `__FMA__`) | **Yes** — balanced 2-way SSE tree `(t0 + t1) + (t2 + t3)` | `HMM_LinearCombineV4M4`, `HMM_MulM4` (4×), `HMM_MulM4V4` (1×), C11 `HMM_Mul`, C++ `operator*` | Halves adder dependency depth (3 serial adds → 2 tree levels) |
| x86-64 FMA (`HANDMADE_MATH__USE_SSE=1`, `__FMA__` or MSVC `__AVX2__`) | **Yes** — balanced 2-way FMA tree `_mm_add_ps(_mm_fmadd_ps(x0, c0, x1*c1), _mm_fmadd_ps(x2, c2, x3*c3))` | Same callers | 2 muls + 2 FMAs + 1 add; latency 1 mul + 1 FMA + 1 add |
| ARM64 NEON (`HANDMADE_MATH__USE_NEON=1`) | **No** (bypassed; existing `vmulq_laneq_f32`/`vfmaq_laneq_f32` path unchanged) | Same callers | No ARM64 speedup claimed |
| Scalar (`HANDMADE_MATH_NO_SIMD` / WASM / non-SIMD) | **No** (bypassed; scalar path unchanged) | Same callers | Identical output & codegen |

## 5. Numerical & Cross-Backend API Contract

- **Precision regime:** **Regime C** (`binary32` / IEEE-754 single precision):
  - **Algebraic equivalence over `ℚ`:** For every row `r ∈ {0,1,2,3}`, the serial sum `((v0·c0 + v1·c1) + v2·c2) + v3·c3` and balanced 2-way tree `(v0·c0 + v1·c1) + (v2·c2 + v3·c3)` are identical in `ℚ` (proved in Rattle using `@rattle_dsp_proofs//dsp_core`'s `dot_4way_assoc_q` / `dot_4way_eq_seq_q`).
  - **Forward rounding-error bound (`Near` / `Estimate`):** For finite inputs with `|v_k| ≤ s`, `|M_{r,k}| ≤ t`, `u = s·t`, `tiny ≤ u`, and `4u ≤ huge`:
    - Upstream serial unfused (`((p0 + p1) + p2) + p3`): `Near (4u) (13 · ulp(binary32) · u)`
    - Balanced 2-way unfused (`(p0 + p1) + (p2 + p3)`): `Near (4u) (12 · ulp(binary32) · u)` (strictly tighter)
    - Balanced 2-way FMA (`fma(v0, c0, v1·c1) + fma(v2, c2, v3·c3)`): `Near (4u) (10 · ulp(binary32) · u)` (strictly tighter, matching NEON FMA precision class)
- **Two references:**
  1. **Previous implementation (compatibility oracle):** Unmodified upstream `HandmadeMath.h` (`661fef0`) built with `-ffp-contract=off`. Note: reassociating FP32 addition (and fusing FMA when `__FMA__` is enabled) is a Regime C change, so outputs can differ from serial unfused by rounding-level ULPs (and more under near-exact cancellation). Every differing output is counted and compared against the independent reference.
  2. **Independent reference (accuracy):** Exact `double` (53-bit significand — exact for every 24-bit `float × float` product, cross-checked against exact `ℚ` `fractions.Fraction` in Python) rounded once to `float` at the end.

## 6. Stack Frame Budget

- All modified code is `static inline` in `HandmadeMath.h`.
- Baseline non-inlined wrapper stack frames (`gcc -O3 -fstack-usage`) will be recorded in `FLOW_LEDGER.md`.
- Hard threshold: `0` B stack growth (must stay register-only, well below the 4 KB / 32 KB thresholds).

## 7. Role of Rattle on Each Target

- **x86-64 Linux:** Proved `#![total]`, `proved = True`, 0-axiom Rattle crates (`handmademath_base`, `handmademath_opt`) + C ABI bridge (`libhandmademath_rattle.so`) providing verified serial, balanced-tree, and AVX2 `f32x8` FMA reference kernels and C FFI parity/benchmark ceilings.
- **ARM64 / WASM / Windows / macOS:** Native C/C++ `HandmadeMath.h` patch ships with zero Rattle dependencies. Rattle proofs cover the x86-64 Rattle kernels in `rattle_opt/` only — never the C/C++ header patch.
