/*
 * matrix.c - determinant and linear systems with partial pivoting.
 *
 * Work on a private row-major copy. Append no columns for det, one
 * right-hand side for solve or the identity for inverse. Row exchanges
 * and elimination then apply to all right-hand sides in one pass.
 */
#include "intern.h"

enum operation { DETERMINANT, SOLVE, INVERSE };

/* The larger component gives a pivot score even if the modulus overflows. */
static double magnitude(const cx_t *z)
{
    double x = fabs(z->re), y = fabs(z->im);

    return x > y ? x : y;
}

/* Shared update for forward elimination and back substitution. */
static int subtract_product(cx_t *dst, const cx_t *a, const cx_t *b)
{
    cx_t term;
    int rc = cx_mul(&term, a, b);

    return rc == RPN_OK ? cx_sub(dst, dst, &term) : rc;
}

/* Column k minus a combination of earlier columns leaves the pivot as
 * its residual. Recover the weights by back substitution in U. Estimate
 * cancellation from the terms contributing to this row of L U, so a
 * small independent diagonal entry still passes. An unrepresentable
 * weight alone is not evidence that the pivot is zero. */
static int singular(const cx_t *w, size_t width, size_t k, cx_t *x)
{
    const cx_t *row = w + k * width, *u;
    double pivot = magnitude(&row[k]), error = 0.0;
    double scale, weight;
    size_t i, j, first;
    cx_t sum;

    if (pivot == 0.0) {
        return 1;
    }
    for (first = 0; first < k && magnitude(&row[first]) == 0.0; first++) {
        /* These rows did not contribute to the pivot. */
    }
    cx_set(&x[k], 1.0, 0.0);
    for (i = k; i > first; i--) {
        u = w + (i - 1) * width;
        cx_set(&sum, 0.0, 0.0);
        scale = 0.0;
        for (j = i; j <= k; j++) {
            scale += (DBL_EPSILON * magnitude(&u[j])) * magnitude(&x[j]);
            if (i > first + 1 && subtract_product(&sum, &u[j], &x[j]) != RPN_OK) {
                return 0;
            }
        }
        weight = magnitude(&row[i - 1]);
        if (weight > 0.0) {
            error += weight * scale;
            if (pivot <= (k + 1) * error) {
                return 1;
            }
        }
        if (i > first + 1 && cx_div(&x[i - 1], &sum, &u[i - 1]) != RPN_OK) {
            return 0;
        }
    }
    return 0;
}

/* Scale the entire equation, including earlier multipliers and all
 * right-hand sides. The determinant needs the opposite exponent. */
static int scale_row(cx_t *row, size_t width, int bits, long *shift)
{
    size_t i;
    cx_t scaled;

    for (i = 0; i < width; i++) {
        scaled.re = ldexp(row[i].re, bits);
        scaled.im = ldexp(row[i].im, bits);
        if (!RPN_FINITE(scaled.re) || !RPN_FINITE(scaled.im) ||
            ldexp(scaled.re, -bits) != row[i].re ||
            ldexp(scaled.im, -bits) != row[i].im) {
            return RPN_E_REAL_OVERFLOW;
        }
        row[i] = scaled;
    }
    if (shift) {
        *shift -= bits;
    }
    return RPN_OK;
}

/* Retry an overflowing subtraction after scaling the whole equation,
 * including the multiplier and every right-hand side. Reserve room for
 * both products of a complex component and the subtraction. Reject any
 * scaling that would lose information at the other end of the range. */
static int update_row(cx_t *row, size_t width, size_t j, size_t k,
                      const cx_t *other, long *shift)
{
    cx_t value = row[j];
    int a, b, bits, rc;

    rc = subtract_product(&value, &row[k], other);
    if (rc == RPN_E_REAL_OVERFLOW) {
        frexp(magnitude(&row[k]), &a);
        frexp(magnitude(other), &b);
        bits = a + b > DBL_MAX_EXP ? a + b - DBL_MAX_EXP + 3 : 3;
        rc = scale_row(row, width, -bits, shift);
        if (rc != RPN_OK) {
            return rc;
        }
        return subtract_product(&row[j], &row[k], other);
    }
    if (rc == RPN_OK) {
        row[j] = value;
    }
    return rc;
}

/* A small entry may share a row with a large coefficient or RHS.
 * Before computing any multipliers, move the part of the exponent
 * adjustment that cannot fit in those rows onto the pivot equation. */
static int balance_pivot(cx_t *top, size_t count, size_t width, size_t k,
                         int *exponent, long *shift)
{
    size_t i, j;
    int a, bits, largest, down = 0;
    const cx_t *row;
    double m;

    for (i = 1; i < count; i++) {
        row = top + i * width;
        m = magnitude(&row[k]);
        if (m == 0.0) {
            continue;
        }
        frexp(m, &a);
        bits = *exponent - a + DBL_MIN_EXP + 2;
        if (bits <= down) {
            continue;
        }
        for (j = 0; j < width; j++) {
            if (magnitude(&row[j]) > m) {
                m = magnitude(&row[j]);
            }
        }
        frexp(m, &largest);
        bits -= DBL_MAX_EXP - 1 - largest;
        if (bits > down) {
            down = bits;
        }
    }
    *exponent -= down;
    return down ? scale_row(top, width, -down, shift) : RPN_OK;
}

static int eliminate(cx_t *w, size_t n, size_t width, int *sign, long *shift)
{
    size_t i, j, k, pivot;
    cx_t *x = w + n * width;
    cx_t *row, *top;
    cx_t factor, tmp;
    int rc, a, b, bits;

    *sign = 1;
    *shift = 0;
    for (k = 0; k < n; k++) {
        top = w + k * width;
        pivot = k;
        for (i = k + 1; i < n; i++) {
            if (magnitude(&w[i * width + k]) > magnitude(&w[pivot * width + k])) {
                pivot = i;
            }
        }
        if (pivot != k) {
            row = w + pivot * width;
            for (j = 0; j < width; j++) {
                tmp = top[j];
                top[j] = row[j];
                row[j] = tmp;
            }
            *sign = -*sign;
        }
        if (singular(w, width, k, x)) {
            return RPN_E_DOMAIN;
        }
        frexp(magnitude(&top[k]), &b);
        rc = balance_pivot(top, n - k, width, k, &b, shift);
        if (rc != RPN_OK) {
            return rc;
        }
        for (i = k + 1; i < n; i++) {
            row = w + i * width;
            if (magnitude(&row[k]) == 0.0) {
                continue;
            }
            /* Keep the multiplier normal even when the pivot dwarfs
             * this entry. Allow two bits for complex division. */
            frexp(magnitude(&row[k]), &a);
            bits = b - a + DBL_MIN_EXP + 2;
            if (bits > 0) {
                rc = scale_row(row, width, bits, shift);
                if (rc != RPN_OK) {
                    return rc;
                }
            }
            rc = cx_div(&factor, &row[k], &top[k]);
            if (rc != RPN_OK) {
                return rc;
            }
            row[k] = factor;
            for (j = k + 1; j < width; j++) {
                rc = update_row(row, width, j, k, &top[j], shift);
                if (rc != RPN_OK) {
                    return rc;
                }
            }
        }
    }
    return RPN_OK;
}

/* A single exponent for a complex pivot can erase its smaller component.
 * Keep the two binary exponents independent until the final conversion.
 * Normal fractions have magnitude in [0.5, 1), products in [0.25, 1). */
typedef struct scaled_t {
    double fraction;
    long exponent;
} scaled_t;

static scaled_t product(scaled_t a, double b)
{
    int e;

    a.fraction *= frexp(b, &e);
    a.exponent += e;
    return a;
}

/* Align two products for one component of the complex multiplication.
 * Terms further apart than the mantissa plus two bits cannot affect
 * this sum. Handle zero separately because its exponent is arbitrary. */
static scaled_t add_products(scaled_t a, scaled_t b)
{
    scaled_t tmp;
    long gap;
    int e;

    if (a.fraction == 0.0 || (b.fraction != 0.0 && b.exponent > a.exponent)) {
        tmp = a;
        a = b;
        b = tmp;
    }
    gap = a.exponent - b.exponent;
    if (b.fraction != 0.0 && gap <= DBL_MANT_DIG + 2) {
        a.fraction += ldexp(b.fraction, -(int)gap);
    }
    a.fraction = frexp(a.fraction, &e);
    a.exponent += e;
    return a;
}

static double component(scaled_t a)
{
    if (a.fraction == 0.0 || a.exponent < DBL_MIN_EXP - DBL_MANT_DIG) {
        return 0.0;
    }
    if (a.exponent > DBL_MAX_EXP) {
        return RPN_BIG;   /* rejected by the scalar result checks */
    }
    return ldexp(a.fraction, (int)a.exponent);
}

static int determinant(const cx_t *w, size_t n, int sign, long shift,
                       rpn_tag_t type, rpn_value_t *out)
{
    scaled_t re, im, next;
    const cx_t *z;
    cx_t d;
    size_t i;

    re.fraction = 0.5 * sign;
    re.exponent = 1 + shift;  /* undo scaling of the elimination rows */
    im.fraction = 0.0;
    im.exponent = 0;
    for (i = 0; i < n; i++) {
        z = &w[i * n + i];
        next = add_products(product(re, z->re), product(im, -z->im));
        im = add_products(product(re, z->im), product(im, z->re));
        re = next;
    }
    cx_set(&d, component(re), component(im));
    return type == RPN_T_COMPLEX ? rpn_ret_cx(out, &d) : rpn_ret_real(out, d.re);
}

/* Overwrite the appended columns with the solutions, bottom row first. */
static int back_substitute(cx_t *w, size_t n, size_t width)
{
    size_t i, j, k;
    cx_t *row;
    int rc;

    for (i = n; i > 0; i--) {
        row = w + (i - 1) * width;
        /* Finish all subtractions before dividing. A retry may rescale
         * every right-hand side in the current row together. */
        for (k = i; k < n; k++) {
            for (j = n; j < width; j++) {
                rc = update_row(row, width, j, k, &w[k * width + j], NULL);
                if (rc != RPN_OK) {
                    return rc;
                }
            }
        }
        for (j = n; j < width; j++) {
            rc = cx_div(&row[j], &row[j], &row[i - 1]);
            if (rc != RPN_OK) {
                return rc;
            }
        }
    }
    return RPN_OK;
}

static int compute(const rpn_array_t *a, const rpn_array_t *b, enum operation op,
                   cx_t *w, size_t width, rpn_value_t *out)
{
    size_t i, j, n = a->rows, index = 0;
    rpn_tag_t type = b && b->type == RPN_T_COMPLEX ? RPN_T_COMPLEX : a->type;
    int sign, rc;
    long shift;

    for (i = 0; i < n; i++) {
        for (j = 0; j < n; j++) {
            rpn_array_get(a, i * n + j, &w[i * width + j]);
        }
        for (j = n; j < width; j++) {
            if (b) {
                rpn_array_get(b, i, &w[i * width + j]);
            } else {
                cx_set(&w[i * width + j], i == j - n ? 1.0 : 0.0, 0.0);
            }
        }
    }
    rc = eliminate(w, n, width, &sign, &shift);
    if (rc != RPN_OK) {
        return rc;
    }
    if (op == DETERMINANT) {
        return determinant(w, n, sign, shift, type, out);
    }
    rc = back_substitute(w, n, width);
    if (rc != RPN_OK) {
        return rc;
    }
    rc = rpn_array_alloc(a->owner, b ? RPN_T_VECTOR : RPN_T_MATRIX,
                         n, width - n, type, NULL, out);
    if (rc != RPN_OK) {
        return rc;
    }
    for (i = 0; i < n; i++) {
        for (j = n; j < width; j++) {
            rpn_array_put(out->u.array, index++, &w[i * width + j]);
        }
    }
    return RPN_OK;
}

static int system_op(rpn_ctx_t *c, enum operation op)
{
    const rpn_value_t *v = &STK_AT(c, op == SOLVE);
    const rpn_array_t *a, *b = NULL;
    rpn_value_t result;
    size_t n, width;
    cx_t *w;
    int rc;

    if (v->tag != RPN_T_MATRIX) {
        return RPN_E_TYPE;
    }
    a = v->u.array;
    n = a->rows;
    if (n != a->cols) {
        return RPN_E_BAD_ARG;
    }
    width = n;
    if (op == SOLVE) {
        if (STK_AT(c, 0).tag != RPN_T_VECTOR) {
            return RPN_E_TYPE;
        }
        b = STK_AT(c, 0).u.array;
        if (b->rows != n) {
            return RPN_E_BAD_ARG;
        }
        width++;
    } else if (op == INVERSE) {
        width += n;
    }
    /* One scratch row holds the column weights for the pivot test. */
    if (n > (size_t)-1 / sizeof *w / (width + 1) ||
        (op != DETERMINANT && n > c->array_max / (width - n))) {
        return RPN_E_BAD_ARG;
    }
    w = (cx_t *)c->env.alloc(c->env.user, n * (width + 1) * sizeof *w);
    if (!w) {
        return RPN_E_NOMEM;
    }
    rc = compute(a, b, op, w, width, &result);
    c->env.release(c->env.user, w);
    if (rc == RPN_OK) {
        if (op == SOLVE) {
            rpn_stk_drop(c, 1);
        }
        rpn_val_move(&STK_AT(c, 0), &result);
    }
    return rc;
}

static int c_det(rpn_ctx_t *c)     { return system_op(c, DETERMINANT); }
static int c_solve(rpn_ctx_t *c)   { return system_op(c, SOLVE); }
static int c_inverse(rpn_ctx_t *c) { return system_op(c, INVERSE); }

const rpn_cmd_t rpn_matrix_cmds[] = {
    { "det",     NULL, 1, CMD_LASTX, c_det     },
    { "solve",   NULL, 2, CMD_LASTX, c_solve   },
    { "inverse", NULL, 1, CMD_LASTX, c_inverse },
    { NULL,      NULL, 0, 0,         NULL      }
};
