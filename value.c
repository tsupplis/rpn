/*
 * value.c - value ownership, scalar constructors and number parsing.
 *
 * Literal grammar (after lower-casing):
 *     int     :  [+-] digits
 *     real    :  [+-] ( digits [ "." [digits] ] | "." digits ) [ "e" [+-] digits ]
 *                where a "." or an exponent makes the literal real.
 *     complex :  "(" scalar "," scalar ")"   no spaces, each scalar an int
 *                or a real; the value is always complex.
 * A lone "+", "-", "." or "e" is not a number.
 */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "intern.h"

/* ---- ownership ----------------------------------------------------- */

#if RPN_HAS_ARRAYS
int rpn_is_array(const rpn_value_t *v)
{
    return v->tag == RPN_T_VECTOR || v->tag == RPN_T_MATRIX;
}
#endif

/* Scalars own no external storage. A move empties its source without
 * releasing what it has just transferred to the destination. */
static void empty_value(rpn_value_t *v)
{
    v->tag = RPN_T_INT;
    v->u.i = 0L;
}

void rpn_val_drop(rpn_value_t *v)
{
#if RPN_HAS_ARRAYS
    if (rpn_is_array(v)) {
        rpn_array_t *a = v->u.array;
        rpn_env_t *env = &a->owner->env;

        if (--a->refs == 0) {
            env->release(env->user, a->data);
            env->release(env->user, a);
        }
    }
#endif
    empty_value(v);
}

void rpn_val_copy(rpn_value_t *dst, const rpn_value_t *src)
{
    if (dst != src) {
#if RPN_HAS_ARRAYS
        if (rpn_is_array(src)) {
            src->u.array->refs++;
        }
        rpn_val_drop(dst);
#endif
        *dst = *src;
    }
}

void rpn_val_move(rpn_value_t *dst, rpn_value_t *src)
{
    if (dst != src) {
#if RPN_HAS_ARRAYS
        rpn_val_drop(dst);
#endif
        *dst = *src;
        empty_value(src);
    }
}

#if RPN_HAS_ARRAYS
int rpn_value_retain(rpn_ctx_t *c, const rpn_value_t *v, rpn_value_t *out)
{
    if (!c || !v || !out || out == v) {
        return RPN_E_BAD_ARG;
    }
    if (rpn_is_array(v) && v->u.array) {
        if (v->u.array->owner != c) {
            return RPN_E_BAD_ARG;
        }
    } else if (v->tag != RPN_T_INT && v->tag != RPN_T_REAL &&
               v->tag != RPN_T_COMPLEX) {
        return RPN_E_TYPE;
    }
    empty_value(out);
    rpn_val_copy(out, v);
    return RPN_OK;
}

void rpn_value_release(rpn_value_t *v)
{
    if (v) {
        rpn_val_drop(v);
    }
}
#endif

/* ---- constructors -------------------------------------------------- */

rpn_value_t rpn_value_int(long i)
{
    rpn_value_t v;

    memset(&v, 0, sizeof v);
    v.tag = RPN_T_INT;
    v.u.i = i;
    return v;
}

rpn_value_t rpn_value_real(double r)
{
    rpn_value_t v;

    memset(&v, 0, sizeof v);
    v.tag = RPN_T_REAL;
    v.u.r = r;
    return v;
}

rpn_value_t rpn_value_complex(double re, double im)
{
    rpn_value_t v;

    memset(&v, 0, sizeof v);
    v.tag = RPN_T_COMPLEX;
    v.u.c.re = re;
    v.u.c.im = im;
    return v;
}

/* ---- parsing ------------------------------------------------------- */

/* Parses the digits of an integer literal. Returns 0 on overflow. */
static int parse_int(const char *p, int neg, long *out)
{
    unsigned long acc = 0;
    unsigned long limit = neg ? (unsigned long)LONG_MAX + 1UL
                              : (unsigned long)LONG_MAX;
    unsigned long d;

    for (; isdigit((unsigned char)*p); p++) {
        d = (unsigned long)(*p - '0');
        if (acc > (limit - d) / 10UL) {
            return 0;
        }
        acc = acc * 10UL + d;
    }
    if (acc == 0UL) {
        *out = 0L;
    } else if (neg) {
        *out = -(long)(acc - 1UL) - 1L;
    } else {
        *out = (long)acc;
    }
    return 1;
}

/* Parses an int or real literal (not a complex one). */
static int scalar_parse(const char *s, rpn_value_t *out, int *err)
{
    const char *p = s;
    const char *q;
    int neg = 0;
    int is_real = 0;
    size_t ni, nf = 0;
    long iv;
    double rv;

    if (*p == '+' || *p == '-') {
        neg = (*p == '-');
        p++;
    }
    q = p;
    while (isdigit((unsigned char)*p)) {
        p++;
    }
    ni = (size_t)(p - q);
    if (*p == '.') {
        is_real = 1;
        p++;
        q = p;
        while (isdigit((unsigned char)*p)) {
            p++;
        }
        nf = (size_t)(p - q);
    }
    if (ni + nf == 0) {
        return 0;
    }
    if (*p == 'e') {
        p++;
        if (*p == '+' || *p == '-') {
            p++;
        }
        if (!isdigit((unsigned char)*p)) {
            return 0;
        }
        while (isdigit((unsigned char)*p)) {
            p++;
        }
        is_real = 1;
    }
    if (*p != '\0') {
        return 0;
    }

    if (!is_real) {
        const char *digits = s;

        if (*digits == '+' || *digits == '-') {
            digits++;
        }
        if (!parse_int(digits, neg, &iv)) {
            *err = RPN_E_INT_OVERFLOW;
            return -1;
        }
        *out = rpn_value_int(iv);
        return 1;
    }
    rv = strtod(s, NULL);
    if (!RPN_FINITE(rv)) {
        *err = RPN_E_REAL_OVERFLOW;
        return -1;
    }
    *out = rpn_value_real(rv);
    return 1;
}

static double scalar_d(const rpn_value_t *v)
{
    return v->tag == RPN_T_INT ? (double)v->u.i : v->u.r;
}

int rpn_num_parse(const char *s, rpn_value_t *out, int *err)
{
    char part[RPN_MAX_TOKEN + 1];
    const char *comma;
    size_t n, k;
    rpn_value_t re, im;
    int r1, r2;

    if (s[0] != '(') {
        return scalar_parse(s, out, err);
    }
    n = strlen(s);
    comma = strchr(s, ',');
    if (n < 5 || s[n - 1] != ')' || !comma) {
        return 0;
    }
    k = (size_t)(comma - s) - 1;          /* length of the real part */
    if (k >= sizeof part || n - (size_t)(comma - s) - 2 >= sizeof part) {
        *err = RPN_E_TOKEN_TOO_LONG;
        return -1;
    }
    memcpy(part, s + 1, k);
    part[k] = '\0';
    r1 = scalar_parse(part, &re, err);
    if (r1 == 0) {
        return 0;
    }
    k = n - 1 - (size_t)(comma - s) - 1;  /* length of the imaginary part */
    memcpy(part, comma + 1, k);
    part[k] = '\0';
    r2 = scalar_parse(part, &im, err);
    if (r2 == 0) {
        return 0;
    }
    if (r1 < 0 || r2 < 0) {
        return -1;      /* *err was set by scalar_parse */
    }
    *out = rpn_value_complex(scalar_d(&re), scalar_d(&im));
    return 1;
}

int rpn_parse_number(const char *token, rpn_value_t *out)
{
    int err = RPN_OK;

    return rpn_num_parse(token, out, &err);
}
