#ifndef HANDMADEMATH_RATTLE_H
#define HANDMADEMATH_RATTLE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Direct C ABI prototypes for libhandmademath_rattle.so (x86-64 Linux).
 *
 * Every slice parameter is passed as a (ptr, len) pair in float elements.
 * All matrices use HandmadeMath's column-major layout: m[col * 4 + row].
 * Output slices must be non-NULL and must not alias input slices.
 */

/* Preconditions: v_len >= 4, m_len >= 16, out_len >= 4. */
void handmademath_rattle_linear_combine_base(
    const float *v_ptr, size_t v_len,
    const float *m_ptr, size_t m_len,
    float *out_ptr, size_t out_len);

/* Preconditions: left_len >= 16, right_len >= 16, out_len >= 16. */
void handmademath_rattle_mul_m4_base(
    const float *left_ptr, size_t left_len,
    const float *right_ptr, size_t right_len,
    float *out_ptr, size_t out_len);

/* Preconditions: n <= 65536, vs_len >= 4*n, m_len >= 16, out_len >= 4*n. */
void handmademath_rattle_linear_combine_batch_base(
    const float *vs_ptr, size_t vs_len,
    const float *m_ptr, size_t m_len,
    float *out_ptr, size_t out_len,
    size_t n);

/* Preconditions: n <= 65536, lefts_len >= 16*n, rights_len >= 16*n, out_len >= 16*n. */
void handmademath_rattle_mul_m4_batch_base(
    const float *lefts_ptr, size_t lefts_len,
    const float *rights_ptr, size_t rights_len,
    float *out_ptr, size_t out_len,
    size_t n);

/* Preconditions: v_len >= 4, m_len >= 16, out_len >= 4. */
void handmademath_rattle_linear_combine_tree_opt(
    const float *v_ptr, size_t v_len,
    const float *m_ptr, size_t m_len,
    float *out_ptr, size_t out_len);

/* Preconditions: v_len >= 4, m_len >= 16, out_len >= 4. */
void handmademath_rattle_linear_combine_fma_opt(
    const float *v_ptr, size_t v_len,
    const float *m_ptr, size_t m_len,
    float *out_ptr, size_t out_len);

/* Preconditions: left_len >= 16, right_len >= 16, out_len >= 16. */
void handmademath_rattle_mul_m4_tree_opt(
    const float *left_ptr, size_t left_len,
    const float *right_ptr, size_t right_len,
    float *out_ptr, size_t out_len);

/* Preconditions: left_len >= 16, right_len >= 16, out_len >= 16. */
void handmademath_rattle_mul_m4_fma_opt(
    const float *left_ptr, size_t left_len,
    const float *right_ptr, size_t right_len,
    float *out_ptr, size_t out_len);

/* Preconditions: n <= 65536, vs_len >= 4*n, m_len >= 16, out_len >= 4*n. */
void handmademath_rattle_linear_combine_batch_tree_opt(
    const float *vs_ptr, size_t vs_len,
    const float *m_ptr, size_t m_len,
    float *out_ptr, size_t out_len,
    size_t n);

/* Preconditions: n <= 65536, vs_len >= 4*n, m_len >= 16, out_len >= 4*n. */
void handmademath_rattle_linear_combine_batch_fma_opt(
    const float *vs_ptr, size_t vs_len,
    const float *m_ptr, size_t m_len,
    float *out_ptr, size_t out_len,
    size_t n);

/* Preconditions: n <= 65536, lefts_len >= 16*n, rights_len >= 16*n, out_len >= 16*n. */
void handmademath_rattle_mul_m4_batch_fma_opt(
    const float *lefts_ptr, size_t lefts_len,
    const float *rights_ptr, size_t rights_len,
    float *out_ptr, size_t out_len,
    size_t n);

#ifdef __cplusplus
}
#endif

#endif /* HANDMADEMATH_RATTLE_H */
