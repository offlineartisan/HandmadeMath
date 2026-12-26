/*
 * Interleaved single-process A/B benchmark comparing upstream serial SSE
 * HMM_LinearCombineV4M4 / HMM_MulM4 against the optimized HandmadeMath.h
 * header (balanced 2-way SSE2 tree + optional __FMA__ _mm_fmadd_ps).
 */

#define _POSIX_C_SOURCE 200809L

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "HandmadeMath.h"

static inline HMM_Vec4 HMM_LinearCombineV4M4_Upstream(HMM_Vec4 Left, HMM_Mat4 Right)
{
    HMM_Vec4 Result;
#ifdef HANDMADE_MATH__USE_SSE
    Result.SSE = _mm_mul_ps(_mm_shuffle_ps(Left.SSE, Left.SSE, 0x00), Right.Columns[0].SSE);
    Result.SSE = _mm_add_ps(Result.SSE, _mm_mul_ps(_mm_shuffle_ps(Left.SSE, Left.SSE, 0x55), Right.Columns[1].SSE));
    Result.SSE = _mm_add_ps(Result.SSE, _mm_mul_ps(_mm_shuffle_ps(Left.SSE, Left.SSE, 0xaa), Right.Columns[2].SSE));
    Result.SSE = _mm_add_ps(Result.SSE, _mm_mul_ps(_mm_shuffle_ps(Left.SSE, Left.SSE, 0xff), Right.Columns[3].SSE));
#else
    Result = HMM_LinearCombineV4M4(Left, Right);
#endif
    return Result;
}

static inline HMM_Mat4 HMM_MulM4_Upstream(HMM_Mat4 Left, HMM_Mat4 Right)
{
    HMM_Mat4 Result;
    Result.Columns[0] = HMM_LinearCombineV4M4_Upstream(Right.Columns[0], Left);
    Result.Columns[1] = HMM_LinearCombineV4M4_Upstream(Right.Columns[1], Left);
    Result.Columns[2] = HMM_LinearCombineV4M4_Upstream(Right.Columns[2], Left);
    Result.Columns[3] = HMM_LinearCombineV4M4_Upstream(Right.Columns[3], Left);
    return Result;
}

static volatile float g_sink = 0.0f;

static double now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static int cmp_d(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static double med(double *a, int n)
{
    qsort(a, (size_t)n, sizeof(double), cmp_d);
    return (n & 1) ? a[n / 2] : 0.5 * (a[n / 2 - 1] + a[n / 2]);
}

__attribute__((noinline)) static HMM_Vec4 up_lc_chain(HMM_Vec4 v, HMM_Mat4 m, int it)
{
    for (int i = 0; i < it; ++i) v = HMM_LinearCombineV4M4_Upstream(v, m);
    return v;
}
__attribute__((noinline)) static HMM_Vec4 opt_lc_chain(HMM_Vec4 v, HMM_Mat4 m, int it)
{
    for (int i = 0; i < it; ++i) v = HMM_LinearCombineV4M4(v, m);
    return v;
}
__attribute__((noinline)) static HMM_Mat4 up_m4_pre(HMM_Mat4 b, HMM_Mat4 a, int it)
{
    for (int i = 0; i < it; ++i) a = HMM_MulM4_Upstream(b, a);
    return a;
}
__attribute__((noinline)) static HMM_Mat4 opt_m4_pre(HMM_Mat4 b, HMM_Mat4 a, int it)
{
    for (int i = 0; i < it; ++i) a = HMM_MulM4(b, a);
    return a;
}
__attribute__((noinline)) static HMM_Mat4 up_m4_hier(HMM_Mat4 acc, const HMM_Mat4 *nodes, int it)
{
    for (int i = 0; i < it; ++i) acc = HMM_MulM4_Upstream(acc, nodes[i & 63]);
    return acc;
}
__attribute__((noinline)) static HMM_Mat4 opt_m4_hier(HMM_Mat4 acc, const HMM_Mat4 *nodes, int it)
{
    for (int i = 0; i < it; ++i) acc = HMM_MulM4(acc, nodes[i & 63]);
    return acc;
}
__attribute__((noinline)) static void up_lc_batch(const HMM_Vec4 *vs, HMM_Mat4 m, HMM_Vec4 *out, size_t n)
{
    for (size_t i = 0; i < n; ++i) out[i] = HMM_LinearCombineV4M4_Upstream(vs[i], m);
}
__attribute__((noinline)) static void opt_lc_batch(const HMM_Vec4 *vs, HMM_Mat4 m, HMM_Vec4 *out, size_t n)
{
    for (size_t i = 0; i < n; ++i) out[i] = HMM_LinearCombineV4M4(vs[i], m);
}
__attribute__((noinline)) static void up_m4_batch(const HMM_Mat4 *a, const HMM_Mat4 *b, HMM_Mat4 *o, size_t n)
{
    for (size_t i = 0; i < n; ++i) o[i] = HMM_MulM4_Upstream(a[i], b[i]);
}
__attribute__((noinline)) static void opt_m4_batch(const HMM_Mat4 *a, const HMM_Mat4 *b, HMM_Mat4 *o, size_t n)
{
    for (size_t i = 0; i < n; ++i) o[i] = HMM_MulM4(a[i], b[i]);
}

int main(void)
{
    enum { ROUNDS = 31, WARMUP = 6, ITERS = 200000, N_VEC = 4096, N_MAT = 1024, REPS = 64 };
    double u1[ROUNDS], o1[ROUNDS], u2[ROUNDS], o2[ROUNDS], u3[ROUNDS], o3[ROUNDS];
    double u4[ROUNDS], o4[ROUNDS], u5[ROUNDS], o5[ROUNDS];

    HMM_Mat4 m = HMM_Rotate_RH(0.0012345f, HMM_V3(0.57735027f, 0.57735027f, 0.57735027f));
    HMM_Vec4 v = HMM_V4(1.0f, -0.5f, 0.25f, 1.0f);
    HMM_Mat4 nodes[64];
    for (int i = 0; i < 64; ++i) {
        nodes[i] = HMM_Rotate_RH(0.001f * (float)(1 + (i % 13)), HMM_V3(0.57735027f, 0.57735027f, 0.57735027f));
    }
    static HMM_Vec4 vs[N_VEC], vo[N_VEC];
    static HMM_Mat4 la[N_MAT], rb[N_MAT], mo[N_MAT];
    for (size_t i = 0; i < N_VEC; ++i) vs[i] = HMM_V4(1.0f + (float)(i % 97) * 0.01f, -0.5f, 0.25f, 1.0f);
    for (size_t i = 0; i < N_MAT; ++i) { la[i] = m; rb[i] = m; }

    for (int r = -WARMUP; r < ROUNDS; ++r) {
        double t0 = now_ns(); HMM_Vec4 r1 = up_lc_chain(v, m, ITERS); double t1 = now_ns();
        double t2 = now_ns(); HMM_Vec4 r2 = opt_lc_chain(v, m, ITERS); double t3 = now_ns();
        g_sink += r1.X + r2.X;
        if (r >= 0) { u1[r] = (t1 - t0) / ITERS; o1[r] = (t3 - t2) / ITERS; }

        t0 = now_ns(); HMM_Mat4 m1 = up_m4_pre(m, m, ITERS); t1 = now_ns();
        t2 = now_ns(); HMM_Mat4 m2 = opt_m4_pre(m, m, ITERS); t3 = now_ns();
        g_sink += m1.Elements[0][0] + m2.Elements[0][0];
        if (r >= 0) { u2[r] = (t1 - t0) / ITERS; o2[r] = (t3 - t2) / ITERS; }

        t0 = now_ns(); m1 = up_m4_hier(m, nodes, ITERS); t1 = now_ns();
        t2 = now_ns(); m2 = opt_m4_hier(m, nodes, ITERS); t3 = now_ns();
        g_sink += m1.Elements[0][0] + m2.Elements[0][0];
        if (r >= 0) { u3[r] = (t1 - t0) / ITERS; o3[r] = (t3 - t2) / ITERS; }

        t0 = now_ns(); for (int k = 0; k < REPS; ++k) up_lc_batch(vs, m, vo, N_VEC); t1 = now_ns();
        t2 = now_ns(); for (int k = 0; k < REPS; ++k) opt_lc_batch(vs, m, vo, N_VEC); t3 = now_ns();
        g_sink += vo[N_VEC - 1].X;
        if (r >= 0) { u4[r] = (t1 - t0) / (REPS * 1000.0); o4[r] = (t3 - t2) / (REPS * 1000.0); }

        t0 = now_ns(); for (int k = 0; k < REPS; ++k) up_m4_batch(la, rb, mo, N_MAT); t1 = now_ns();
        t2 = now_ns(); for (int k = 0; k < REPS; ++k) opt_m4_batch(la, rb, mo, N_MAT); t3 = now_ns();
        g_sink += mo[N_MAT - 1].Elements[0][0];
        if (r >= 0) { u5[r] = (t1 - t0) / (REPS * 1000.0); o5[r] = (t3 - t2) / (REPS * 1000.0); }
    }

    double mu1 = med(u1, ROUNDS), mo1 = med(o1, ROUNDS);
    double mu2 = med(u2, ROUNDS), mo2 = med(o2, ROUNDS);
    double mu3 = med(u3, ROUNDS), mo3 = med(o3, ROUNDS);
    double mu4 = med(u4, ROUNDS), mo4 = med(o4, ROUNDS);
    double mu5 = med(u5, ROUNDS), mo5 = med(o5, ROUNDS);
    printf("  LC_CHAIN (ns/call):      up=%.3f  opt=%.3f  speedup=%.3fx\n", mu1, mo1, mu1 / mo1);
    printf("  M4_PRE_CHAIN (ns/call):  up=%.3f  opt=%.3f  speedup=%.3fx\n", mu2, mo2, mu2 / mo2);
    printf("  M4_HIER_CHAIN (ns/call): up=%.3f  opt=%.3f  speedup=%.3fx\n", mu3, mo3, mu3 / mo3);
    printf("  LC_BATCH4096 (us):       up=%.3f  opt=%.3f  speedup=%.3fx\n", mu4, mo4, mu4 / mo4);
    printf("  M4_BATCH1024 (us):       up=%.3f  opt=%.3f  speedup=%.3fx\n", mu5, mo5, mu5 / mo5);
    return 0;
}
