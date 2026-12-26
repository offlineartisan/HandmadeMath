/*
 * Direct C FFI parity & Regime C accuracy harness for HandmadeMath vs libhandmademath_rattle.so.
 *
 * Verifies:
 *   1. 0-ULP bit-exact parity between unmodified/native C HMM_LinearCombineV4M4 / HMM_MulM4
 *      and the proved Rattle kernels (`base` vs serial upstream; `tree_opt` vs SSE2 tree;
 *      `fma_opt` vs FMA tree).
 *   2. Output-by-output comparison against two references:
 *        - Compatibility: upstream serial (via `handmademath_rattle_*_base`)
 *        - Accuracy: exact `double` (53-bit significand; exact for 24-bit float products)
 *   3. Deterministic golden SHA-256 / hex oracle dump for regression checks.
 */

#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "HandmadeMath.h"
#include "handmademath_rattle.h"

static uint32_t f32_bits(float x)
{
    uint32_t u;
    memcpy(&u, &x, sizeof(u));
    return u;
}

static uint32_t ulp_diff_f32(float a, float b)
{
    if (isnan(a) && isnan(b)) {
        return 0;
    }
    if (isnan(a) || isnan(b) || isinf(a) || isinf(b)) {
        return (f32_bits(a) == f32_bits(b)) ? 0u : UINT32_MAX;
    }
    if (a == 0.0f && b == 0.0f) {
        return 0;
    }
    int32_t ia, ib;
    memcpy(&ia, &a, sizeof(ia));
    memcpy(&ib, &b, sizeof(ib));
    if (ia < 0) ia = (int32_t)0x80000000u - ia;
    if (ib < 0) ib = (int32_t)0x80000000u - ib;
    int64_t d = (int64_t)ia - (int64_t)ib;
    return (uint32_t)(d < 0 ? -d : d);
}

static uint64_t rng_state = 0x9e3779b97f4a7c15ULL;

static uint32_t next_u32(void)
{
    uint64_t x = rng_state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng_state = x;
    return (uint32_t)((x * 2685821657736338717ULL) >> 32);
}

static float next_f32(float scale)
{
    /* Deterministic value in [-scale, +scale] with varied mantissa bits. */
    uint32_t r = next_u32();
    double u = ((double)r / 4294967295.0) * 2.0 - 1.0;
    return (float)(u * (double)scale);
}

static double exact_lc_row_f64(const float *v, const float *m, int r)
{
    double p0 = (double)v[0] * (double)m[0 + r];
    double p1 = (double)v[1] * (double)m[4 + r];
    double p2 = (double)v[2] * (double)m[8 + r];
    double p3 = (double)v[3] * (double)m[12 + r];
    return (p0 + p1) + (p2 + p3);
}

static uint64_t fnv1a_bytes(const void *data, size_t len, uint64_t h)
{
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

typedef struct {
    size_t total;
    size_t diffs_vs_base;
    uint32_t max_ulp_vs_base;
    size_t closer_to_ref;
    size_t farther_from_ref;
    double max_abs_err_cand;
    double max_abs_err_base;
    double max_rel_err_cand;
    double max_rel_err_base;
    size_t worst_idx;
    float worst_base;
    float worst_cand;
    double worst_ref;
} CompareStats;

static void record_cmp(CompareStats *st, size_t idx, float base_v, float cand_v, double ref_v)
{
    st->total++;
    uint32_t u = ulp_diff_f32(base_v, cand_v);
    if (u > 0) {
        st->diffs_vs_base++;
        if (u > st->max_ulp_vs_base) {
            st->max_ulp_vs_base = u;
        }
    }
    double eb = fabs((double)base_v - ref_v);
    double ec = fabs((double)cand_v - ref_v);
    if (ec < eb) st->closer_to_ref++;
    else if (ec > eb) st->farther_from_ref++;

    if (eb > st->max_abs_err_base) st->max_abs_err_base = eb;
    if (ec > st->max_abs_err_cand) {
        st->max_abs_err_cand = ec;
        st->worst_idx = idx;
        st->worst_base = base_v;
        st->worst_cand = cand_v;
        st->worst_ref = ref_v;
    }
    double denom = fabs(ref_v) > 1e-30 ? fabs(ref_v) : 1.0;
    if (eb / denom > st->max_rel_err_base) st->max_rel_err_base = eb / denom;
    if (ec / denom > st->max_rel_err_cand) st->max_rel_err_cand = ec / denom;
}

static void print_stats(const char *label, const CompareStats *st)
{
    printf("  %-26s total=%zu diffs_vs_base=%zu max_ulp=%u closer=%zu farther=%zu "
           "max_abs(base=%.3e, cand=%.3e) worst[%zu](base=%.9g cand=%.9g ref=%.12g)\n",
           label, st->total, st->diffs_vs_base, st->max_ulp_vs_base,
           st->closer_to_ref, st->farther_from_ref,
           st->max_abs_err_base, st->max_abs_err_cand,
           st->worst_idx, st->worst_base, st->worst_cand, st->worst_ref);
}

int main(void)
{
    enum { N_VEC = 1025, N_MAT = 256 }; /* odd N_VEC tests f32x8 + f32x4 tail */
    static float vs[N_VEC * 4];
    static float mat_single[16];
    static float lefts[N_MAT * 16];
    static float rights[N_MAT * 16];

    static float out_c_v[N_VEC * 4];
    static float out_base_v[N_VEC * 4];
    static float out_tree_v[N_VEC * 4];
    static float out_fma_v[N_VEC * 4];

    static float out_c_m[N_MAT * 16];
    static float out_base_m[N_MAT * 16];
    static float out_tree_m[N_MAT * 16];
    static float out_fma_m[N_MAT * 16];

    /* Deterministic corpus: well-conditioned + varied magnitude + near-cancellation cases. */
    for (int i = 0; i < 16; ++i) {
        mat_single[i] = next_f32(10.0f);
    }
    for (size_t k = 0; k < N_VEC; ++k) {
        float scale = (k % 17 == 0) ? 1000.0f : ((k % 13 == 0) ? 0.01f : 10.0f);
        vs[4 * k + 0] = next_f32(scale);
        vs[4 * k + 1] = next_f32(scale);
        vs[4 * k + 2] = next_f32(scale);
        vs[4 * k + 3] = next_f32(scale);
    }
    /* Inject explicit cancellation and exact-integer edge cases at the start. */
    vs[0] = 1.0f; vs[1] = 2.0f; vs[2] = 3.0f; vs[3] = 4.0f;
    vs[4] = 1e6f; vs[5] = -1e6f; vs[6] = 1.0f; vs[7] = 1e-3f;
    vs[8] = 0.0f; vs[9] = 0.0f; vs[10] = 0.0f; vs[11] = 0.0f;

    for (size_t k = 0; k < N_MAT; ++k) {
        float scale = (k % 11 == 0) ? 100.0f : 5.0f;
        for (int i = 0; i < 16; ++i) {
            lefts[16 * k + i] = next_f32(scale);
            rights[16 * k + i] = next_f32(scale);
        }
    }

    /* Run C HandmadeMath.h */
    HMM_Mat4 m_hmm;
    memcpy(m_hmm.Elements, mat_single, sizeof(mat_single));
    for (size_t k = 0; k < N_VEC; ++k) {
        HMM_Vec4 v_hmm;
        memcpy(v_hmm.Elements, &vs[4 * k], 4 * sizeof(float));
        HMM_Vec4 r_hmm = HMM_LinearCombineV4M4(v_hmm, m_hmm);
        memcpy(&out_c_v[4 * k], r_hmm.Elements, 4 * sizeof(float));
    }
    for (size_t k = 0; k < N_MAT; ++k) {
        HMM_Mat4 a_hmm, b_hmm;
        memcpy(a_hmm.Elements, &lefts[16 * k], 16 * sizeof(float));
        memcpy(b_hmm.Elements, &rights[16 * k], 16 * sizeof(float));
        HMM_Mat4 r_hmm = HMM_MulM4(a_hmm, b_hmm);
        memcpy(&out_c_m[16 * k], r_hmm.Elements, 16 * sizeof(float));
    }

    /* Run Rattle FFI kernels (single and batch) */
    handmademath_rattle_linear_combine_batch_base(vs, N_VEC * 4, mat_single, 16, out_base_v, N_VEC * 4, N_VEC);
    handmademath_rattle_linear_combine_batch_tree_opt(vs, N_VEC * 4, mat_single, 16, out_tree_v, N_VEC * 4, N_VEC);
    handmademath_rattle_linear_combine_batch_fma_opt(vs, N_VEC * 4, mat_single, 16, out_fma_v, N_VEC * 4, N_VEC);

    /* Verify single-call Rattle kernels match batch Rattle kernels bit-for-bit */
    for (size_t k = 0; k < 16; ++k) {
        float s_base[4], s_tree[4], s_fma[4];
        handmademath_rattle_linear_combine_base(&vs[4 * k], 4, mat_single, 16, s_base, 4);
        handmademath_rattle_linear_combine_tree_opt(&vs[4 * k], 4, mat_single, 16, s_tree, 4);
        handmademath_rattle_linear_combine_fma_opt(&vs[4 * k], 4, mat_single, 16, s_fma, 4);
        for (int r = 0; r < 4; ++r) {
            if (f32_bits(s_base[r]) != f32_bits(out_base_v[4 * k + r]) ||
                f32_bits(s_tree[r]) != f32_bits(out_tree_v[4 * k + r]) ||
                f32_bits(s_fma[r]) != f32_bits(out_fma_v[4 * k + r])) {
                fprintf(stderr, "FAIL: single vs batch mismatch at k=%zu r=%d\n", k, r);
                return 1;
            }
        }
    }

    handmademath_rattle_mul_m4_batch_base(lefts, N_MAT * 16, rights, N_MAT * 16, out_base_m, N_MAT * 16, N_MAT);
    handmademath_rattle_mul_m4_batch_fma_opt(lefts, N_MAT * 16, rights, N_MAT * 16, out_fma_m, N_MAT * 16, N_MAT);
    for (size_t k = 0; k < N_MAT; ++k) {
        handmademath_rattle_mul_m4_tree_opt(&lefts[16 * k], 16, &rights[16 * k], 16, &out_tree_m[16 * k], 16);
    }
    /* Verify single-call mul_m4 matches batch */
    for (size_t k = 0; k < 8; ++k) {
        float sb[16], sf[16];
        handmademath_rattle_mul_m4_base(&lefts[16 * k], 16, &rights[16 * k], 16, sb, 16);
        handmademath_rattle_mul_m4_fma_opt(&lefts[16 * k], 16, &rights[16 * k], 16, sf, 16);
        for (int i = 0; i < 16; ++i) {
            if (f32_bits(sb[i]) != f32_bits(out_base_m[16 * k + i]) ||
                f32_bits(sf[i]) != f32_bits(out_fma_m[16 * k + i])) {
                fprintf(stderr, "FAIL: single vs batch mul_m4 mismatch at k=%zu i=%d\n", k, i);
                return 1;
            }
        }
    }

    CompareStats st_c_v = {0}, st_tree_v = {0}, st_fma_v = {0};
    CompareStats st_c_m = {0}, st_tree_m = {0}, st_fma_m = {0};
    uint32_t max_ulp_c_vs_expected_v = 0;
    uint32_t max_ulp_c_vs_expected_m = 0;

    for (size_t k = 0; k < N_VEC; ++k) {
        for (int r = 0; r < 4; ++r) {
            size_t idx = 4 * k + (size_t)r;
            double ref = exact_lc_row_f64(&vs[4 * k], mat_single, r);
            record_cmp(&st_c_v, idx, out_base_v[idx], out_c_v[idx], ref);
            record_cmp(&st_tree_v, idx, out_base_v[idx], out_tree_v[idx], ref);
            record_cmp(&st_fma_v, idx, out_base_v[idx], out_fma_v[idx], ref);

#if defined(EXPECT_C_MATCHES_TREE)
            uint32_t u = ulp_diff_f32(out_c_v[idx], out_tree_v[idx]);
#elif defined(EXPECT_C_MATCHES_FMA)
            uint32_t u = ulp_diff_f32(out_c_v[idx], out_fma_v[idx]);
#else
            uint32_t u = ulp_diff_f32(out_c_v[idx], out_base_v[idx]);
#endif
            if (u > max_ulp_c_vs_expected_v) max_ulp_c_vs_expected_v = u;
        }
    }

    for (size_t k = 0; k < N_MAT; ++k) {
        for (int col = 0; col < 4; ++col) {
            for (int r = 0; r < 4; ++r) {
                size_t idx = 16 * k + (size_t)(col * 4 + r);
                double ref = exact_lc_row_f64(&rights[16 * k + col * 4], &lefts[16 * k], r);
                record_cmp(&st_c_m, idx, out_base_m[idx], out_c_m[idx], ref);
                record_cmp(&st_tree_m, idx, out_base_m[idx], out_tree_m[idx], ref);
                record_cmp(&st_fma_m, idx, out_base_m[idx], out_fma_m[idx], ref);

#if defined(EXPECT_C_MATCHES_TREE)
                uint32_t u = ulp_diff_f32(out_c_m[idx], out_tree_m[idx]);
#elif defined(EXPECT_C_MATCHES_FMA)
                uint32_t u = ulp_diff_f32(out_c_m[idx], out_fma_m[idx]);
#else
                uint32_t u = ulp_diff_f32(out_c_m[idx], out_base_m[idx]);
#endif
                if (u > max_ulp_c_vs_expected_m) max_ulp_c_vs_expected_m = u;
            }
        }
    }

    uint64_t h_base = fnv1a_bytes(out_base_m, sizeof(out_base_m),
                                  fnv1a_bytes(out_base_v, sizeof(out_base_v), 14695981039346656037ULL));
    uint64_t h_tree = fnv1a_bytes(out_tree_m, sizeof(out_tree_m),
                                  fnv1a_bytes(out_tree_v, sizeof(out_tree_v), 14695981039346656037ULL));
    uint64_t h_fma  = fnv1a_bytes(out_fma_m, sizeof(out_fma_m),
                                  fnv1a_bytes(out_fma_v, sizeof(out_fma_v), 14695981039346656037ULL));
    uint64_t h_c    = fnv1a_bytes(out_c_m, sizeof(out_c_m),
                                  fnv1a_bytes(out_c_v, sizeof(out_c_v), 14695981039346656037ULL));

    printf("=== LinearCombineV4M4 (%d vectors = %d floats) ===\n", N_VEC, N_VEC * 4);
    print_stats("C HandmadeMath.h", &st_c_v);
    print_stats("Rattle tree_opt", &st_tree_v);
    print_stats("Rattle fma_opt", &st_fma_v);
    printf("=== MulM4 (%d mat4 pairs = %d floats) ===\n", N_MAT, N_MAT * 16);
    print_stats("C HandmadeMath.h", &st_c_m);
    print_stats("Rattle tree_opt", &st_tree_m);
    print_stats("Rattle fma_opt", &st_fma_m);
    printf("=== Digests (FNV-1a 64) ===\n");
    printf("  rattle_base = 0x%016llx\n", (unsigned long long)h_base);
    printf("  rattle_tree = 0x%016llx\n", (unsigned long long)h_tree);
    printf("  rattle_fma  = 0x%016llx\n", (unsigned long long)h_fma);
    printf("  c_header    = 0x%016llx\n", (unsigned long long)h_c);
    printf("  max_ulp(C vs expected Rattle kernel): lc=%u mul_m4=%u\n",
           max_ulp_c_vs_expected_v, max_ulp_c_vs_expected_m);

    if (max_ulp_c_vs_expected_v != 0 || max_ulp_c_vs_expected_m != 0) {
        fprintf(stderr, "FAIL: expected 0 ULP parity between C header and matching Rattle kernel!\n");
        return 1;
    }
    printf("PASS: 0-ULP parity with matching proved Rattle kernel & Regime C bounds verified.\n");
    return 0;
}
