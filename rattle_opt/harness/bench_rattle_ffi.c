/*
 * Pinned CPU-0 benchmark harness comparing:
 *   - C HandmadeMath.h (`HMM_LinearCombineV4M4` and `HMM_MulM4`)
 *   - Proved Rattle FFI kernels (`rattle_base`, `rattle_tree_opt`, `rattle_fma_opt`)
 *
 * Measures both:
 *   1. Latency-bound dependency chains (skeletal hierarchy / transform chain:
 *      v = HMM_LinearCombineV4M4(v, M) and M = HMM_MulM4(M, A))
 *   2. Throughput batch workloads (N=4096 Vec4 transforms, N=1024 Mat4 multiplies)
 *
 * Uses >= 25 rounds after warmup and reports the median time per call / per batch.
 */

#define _POSIX_C_SOURCE 200809L

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "HandmadeMath.h"
#ifndef BENCH_NO_RATTLE
#include "handmademath_rattle.h"
#endif

static volatile float g_sink = 0.0f;

static double now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static int cmp_double(const void *a, const void *b)
{
    double da = *(const double *)a;
    double db = *(const double *)b;
    return (da > db) - (da < db);
}

static double median(double *arr, int n)
{
    qsort(arr, (size_t)n, sizeof(double), cmp_double);
    if (n % 2 == 1) return arr[n / 2];
    return 0.5 * (arr[n / 2 - 1] + arr[n / 2]);
}

/* Prevent cross-iteration hoisting while keeping the function body inlined inside the loop. */
__attribute__((noinline))
static HMM_Vec4 bench_c_lc_chain(HMM_Vec4 v, HMM_Mat4 m, int iters)
{
    for (int i = 0; i < iters; ++i) {
        v = HMM_LinearCombineV4M4(v, m);
    }
    return v;
}

__attribute__((noinline))
static HMM_Mat4 bench_c_mulm4_chain(HMM_Mat4 acc, HMM_Mat4 step, int iters)
{
    for (int i = 0; i < iters; ++i) {
        acc = HMM_MulM4(acc, step);
    }
    return acc;
}

__attribute__((noinline))
static void bench_c_lc_batch(const HMM_Vec4 *vs, HMM_Mat4 m, HMM_Vec4 *out, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        out[i] = HMM_LinearCombineV4M4(vs[i], m);
    }
}

__attribute__((noinline))
static void bench_c_mulm4_batch(const HMM_Mat4 *lefts, const HMM_Mat4 *rights, HMM_Mat4 *out, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        out[i] = HMM_MulM4(lefts[i], rights[i]);
    }
}

int main(void)
{
    enum { ROUNDS = 25, WARMUP = 5, CHAIN_ITERS = 200000, N_VEC = 4096, N_MAT = 1024, BATCH_REPS = 64 };
    double samples[ROUNDS];

    /* Orthonormal rotation matrix so chained multiplications stay bounded & finite (no overflow/subnormals). */
    float angle = 0.0012345f;
    HMM_Mat4 m_rot = HMM_Rotate_RH(angle, HMM_V3(0.57735027f, 0.57735027f, 0.57735027f));
    HMM_Vec4 v_init = HMM_V4(1.0f, -0.5f, 0.25f, 1.0f);

    static HMM_Vec4 vs[N_VEC];
    static HMM_Vec4 vs_out[N_VEC];
    static HMM_Mat4 lefts[N_MAT];
    static HMM_Mat4 rights[N_MAT];
    static HMM_Mat4 mats_out[N_MAT];

    for (size_t i = 0; i < N_VEC; ++i) {
        float t = (float)(i % 97) * 0.01f;
        vs[i] = HMM_V4(1.0f + t, -0.5f + t, 0.25f - t, 1.0f);
    }
    for (size_t i = 0; i < N_MAT; ++i) {
        float a = 0.001f * (float)(1 + (i % 31));
        lefts[i] = HMM_Rotate_RH(a, HMM_V3(0.3f, 0.6f, 0.7416198f));
        rights[i] = HMM_Rotate_RH(-a * 0.7f, HMM_V3(0.7f, -0.2f, 0.6855655f));
    }

    /* 1. C LinearCombineV4M4 latency chain */
    for (int r = -WARMUP; r < ROUNDS; ++r) {
        double t0 = now_ns();
        HMM_Vec4 res = bench_c_lc_chain(v_init, m_rot, CHAIN_ITERS);
        double t1 = now_ns();
        g_sink += res.X + res.Y + res.Z + res.W;
        if (r >= 0) samples[r] = (t1 - t0) / (double)CHAIN_ITERS;
    }
    double c_lc_chain_ns = median(samples, ROUNDS);

    /* 2. C MulM4 latency chain */
    for (int r = -WARMUP; r < ROUNDS; ++r) {
        double t0 = now_ns();
        HMM_Mat4 res = bench_c_mulm4_chain(m_rot, m_rot, CHAIN_ITERS);
        double t1 = now_ns();
        g_sink += res.Elements[0][0] + res.Elements[3][3];
        if (r >= 0) samples[r] = (t1 - t0) / (double)CHAIN_ITERS;
    }
    double c_mulm4_chain_ns = median(samples, ROUNDS);

    /* 3. C LinearCombineV4M4 batch (N=4096) */
    for (int r = -WARMUP; r < ROUNDS; ++r) {
        double t0 = now_ns();
        for (int rep = 0; rep < BATCH_REPS; ++rep) {
            bench_c_lc_batch(vs, m_rot, vs_out, N_VEC);
        }
        double t1 = now_ns();
        g_sink += vs_out[N_VEC - 1].X;
        if (r >= 0) samples[r] = (t1 - t0) / ((double)BATCH_REPS * 1000.0); /* us per 4096-vec batch */
    }
    double c_lc_batch_us = median(samples, ROUNDS);

    /* 4. C MulM4 batch (N=1024) */
    for (int r = -WARMUP; r < ROUNDS; ++r) {
        double t0 = now_ns();
        for (int rep = 0; rep < BATCH_REPS; ++rep) {
            bench_c_mulm4_batch(lefts, rights, mats_out, N_MAT);
        }
        double t1 = now_ns();
        g_sink += mats_out[N_MAT - 1].Elements[0][0];
        if (r >= 0) samples[r] = (t1 - t0) / ((double)BATCH_REPS * 1000.0); /* us per 1024-mat batch */
    }
    double c_mulm4_batch_us = median(samples, ROUNDS);

    printf("C_LC_CHAIN_NS=%.3f\n", c_lc_chain_ns);
    printf("C_MULM4_CHAIN_NS=%.3f\n", c_mulm4_chain_ns);
    printf("C_LC_BATCH4096_US=%.3f\n", c_lc_batch_us);
    printf("C_MULM4_BATCH1024_US=%.3f\n", c_mulm4_batch_us);

#ifndef BENCH_NO_RATTLE
    const float *vs_f = (const float *)vs;
    float *vs_out_f = (float *)vs_out;
    const float *m_f = (const float *)m_rot.Elements;
    const float *lefts_f = (const float *)lefts;
    const float *rights_f = (const float *)rights;
    float *mats_out_f = (float *)mats_out;

    /* Rattle batch arms */
    for (int r = -WARMUP; r < ROUNDS; ++r) {
        double t0 = now_ns();
        for (int rep = 0; rep < BATCH_REPS; ++rep) {
            handmademath_rattle_linear_combine_batch_base(vs_f, N_VEC * 4, m_f, 16, vs_out_f, N_VEC * 4, N_VEC);
        }
        double t1 = now_ns();
        g_sink += vs_out_f[0];
        if (r >= 0) samples[r] = (t1 - t0) / ((double)BATCH_REPS * 1000.0);
    }
    double r_base_lc_us = median(samples, ROUNDS);

    for (int r = -WARMUP; r < ROUNDS; ++r) {
        double t0 = now_ns();
        for (int rep = 0; rep < BATCH_REPS; ++rep) {
            handmademath_rattle_linear_combine_batch_tree_opt(vs_f, N_VEC * 4, m_f, 16, vs_out_f, N_VEC * 4, N_VEC);
        }
        double t1 = now_ns();
        g_sink += vs_out_f[0];
        if (r >= 0) samples[r] = (t1 - t0) / ((double)BATCH_REPS * 1000.0);
    }
    double r_tree_lc_us = median(samples, ROUNDS);

    for (int r = -WARMUP; r < ROUNDS; ++r) {
        double t0 = now_ns();
        for (int rep = 0; rep < BATCH_REPS; ++rep) {
            handmademath_rattle_linear_combine_batch_fma_opt(vs_f, N_VEC * 4, m_f, 16, vs_out_f, N_VEC * 4, N_VEC);
        }
        double t1 = now_ns();
        g_sink += vs_out_f[0];
        if (r >= 0) samples[r] = (t1 - t0) / ((double)BATCH_REPS * 1000.0);
    }
    double r_fma_lc_us = median(samples, ROUNDS);

    for (int r = -WARMUP; r < ROUNDS; ++r) {
        double t0 = now_ns();
        for (int rep = 0; rep < BATCH_REPS; ++rep) {
            handmademath_rattle_mul_m4_batch_base(lefts_f, N_MAT * 16, rights_f, N_MAT * 16, mats_out_f, N_MAT * 16, N_MAT);
        }
        double t1 = now_ns();
        g_sink += mats_out_f[0];
        if (r >= 0) samples[r] = (t1 - t0) / ((double)BATCH_REPS * 1000.0);
    }
    double r_base_m4_us = median(samples, ROUNDS);

    for (int r = -WARMUP; r < ROUNDS; ++r) {
        double t0 = now_ns();
        for (int rep = 0; rep < BATCH_REPS; ++rep) {
            handmademath_rattle_mul_m4_batch_fma_opt(lefts_f, N_MAT * 16, rights_f, N_MAT * 16, mats_out_f, N_MAT * 16, N_MAT);
        }
        double t1 = now_ns();
        g_sink += mats_out_f[0];
        if (r >= 0) samples[r] = (t1 - t0) / ((double)BATCH_REPS * 1000.0);
    }
    double r_fma_m4_us = median(samples, ROUNDS);

    printf("RATTLE_BASE_LC_BATCH4096_US=%.3f\n", r_base_lc_us);
    printf("RATTLE_TREE_LC_BATCH4096_US=%.3f\n", r_tree_lc_us);
    printf("RATTLE_FMA_LC_BATCH4096_US=%.3f\n", r_fma_lc_us);
    printf("RATTLE_BASE_MULM4_BATCH1024_US=%.3f\n", r_base_m4_us);
    printf("RATTLE_FMA_MULM4_BATCH1024_US=%.3f\n", r_fma_m4_us);
#endif

    return 0;
}
