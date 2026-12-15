/*
 * format.c - bounded scalar and array display in the calculator mode.
 *
 * Display modes (reals and the parts of complex values; ints are never
 * affected):
 *     all   %.12g, with ".0" added when the text has no '.' or 'e'
 *     fix n n digits after the point; |x| >= 1e15 falls back to sci
 *     sci n n digits after the point, exponent form  d.ddde+xx
 *     eng n n digits after the point, exponent a multiple of 3
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "intern.h"

/*
 * Formats a real as the "all" mode does: up to 12 significant digits,
 * without trailing zeros.  The zeros are removed here because some C
 * libraries (Aztec C) do not do it for %g.
 */
static void fmt_all(char *buf, double x, int force_point)
{
    char *e, *end;
    char tail[16];

    sprintf(buf, "%.12g", x);
    e = strchr(buf, 'e');
    tail[0] = '\0';
    if (e != NULL) {
        strcpy(tail, e);
        *e = '\0';
    }
    if (strchr(buf, '.') != NULL) {
        end = buf + strlen(buf);
        while (end[-1] == '0') {
            *--end = '\0';
        }
        if (end[-1] == '.') {
            *--end = '\0';
        }
    }
    strcat(buf, tail);
    if (force_point && strpbrk(buf, ".e") == NULL) {
        strcat(buf, ".0");
    }
}

static void fmt_sci(char *buf, double x, int digits)
{
    sprintf(buf, "%.*e", digits, x);
}

/*
 * Engineering notation: the exponent is a multiple of 3 and the mantissa
 * lies in [1, 1000) (0 prints as 0.00e0).  Rounding can carry a mantissa
 * of 999.99.. up to 1000, which moves it to the next exponent.
 */
static void fmt_eng(char *buf, double x, int digits)
{
    int e, e3 = 0, offset = 0;
    double ax = fabs(x);

    if (ax != 0.0) {
        /* Keep the power of ten used as divisor in the normal range. */
        if (ax < 1e-300) {
            x *= 1e300;
            ax = fabs(x);
            offset = -300;
        }
        e = (int)floor(log10(ax));
        e3 = (e >= 0) ? (e / 3) * 3 : -((-e + 2) / 3) * 3;
        if (ax / pow(10.0, (double)e3) < 1.0) {
            e3 -= 3;
        }
        sprintf(buf, "%.*f", digits, x / pow(10.0, (double)e3));
        if (fabs(atof(buf)) >= 1000.0) {
            e3 += 3;
            sprintf(buf, "%.*f", digits, x / pow(10.0, (double)e3));
        }
    } else {
        sprintf(buf, "%.*f", digits, 0.0);
    }
    sprintf(buf + strlen(buf), "e%d", e3 + offset);
}

static void fmt_real(const rpn_ctx_t *c, char *buf, double x, int force_point)
{
    int mode = c ? c->disp : DISP_ALL;
    int digits = c ? c->digits : 0;

    if (mode == DISP_FIX && fabs(x) < 1e15) {
        sprintf(buf, "%.*f", digits, x);
        if (strchr(buf, '.') == NULL) {
            strcat(buf, ".");
        }
    } else if (mode == DISP_FIX || mode == DISP_SCI) {
        fmt_sci(buf, x, digits);
    } else if (mode == DISP_ENG) {
        fmt_eng(buf, x, digits);
    } else {
        fmt_all(buf, x, force_point);
    }
}

static int fmt_scalar(const rpn_ctx_t *c, const rpn_value_t *v, char *buf,
                      int force_point)
{
    char *p;

    if (v->tag == RPN_T_INT) {
        sprintf(buf, "%ld", v->u.i);
        return 0;
    }
    if (v->tag == RPN_T_REAL) {
        if (!RPN_FINITE(v->u.r)) {
            return -1;
        }
        fmt_real(c, buf, v->u.r, force_point);
        return 0;
    }
    if (v->tag == RPN_T_COMPLEX) {
        if (!RPN_FINITE(v->u.c.re) || !RPN_FINITE(v->u.c.im)) {
            return -1;
        }
        buf[0] = '(';
        fmt_real(c, buf + 1, v->u.c.re, force_point);
        p = buf + strlen(buf);
        *p++ = ',';
        fmt_real(c, p, v->u.c.im, force_point);
        strcat(p, ")");
        return 0;
    }
    return -1;
}

/* Count the entire part even when the caller only wants a prefix.
 * Reserve one byte for the terminator in both the count and the copy. */
static size_t append_part(char *buf, size_t bufsz, size_t used, const char *part)
{
    size_t copy, len = strlen(part);

    if (len >= (size_t)-1 - used) {
        return 0;
    }
    if (used < bufsz) {
        copy = bufsz - used - 1;
        if (copy > len) {
            copy = len;
        }
        memcpy(buf + used, part, copy);
        buf[used + copy] = '\0';
    }
    return used + len + 1;
}

size_t rpn_format_sized(const rpn_ctx_t *c, const rpn_value_t *v, char *buf,
                        size_t bufsz)
{
    char part[RPN_FORMAT_MAX];

    if (!v || (bufsz && !buf)) {
        return 0;
    }
#if RPN_HAS_ARRAYS
    if (rpn_is_array(v)) {
        const rpn_array_t *a = v->u.array;
        rpn_value_t x;
        size_t i, n, need = 1;
        int matrix = v->tag == RPN_T_MATRIX;

        if (!a) {
            return 0;
        }
        n = a->rows * a->cols;
        for (i = 0; i < n; i++) {
            char *p = part;

            if (!i) {
                *p++ = '[';
            }
            if (matrix && i % a->cols == 0) {
                *p++ = '[';
            } else if (i) {
                *p++ = ' ';
            }
            if (rpn_array_at(v, i / a->cols, i % a->cols, &x) ||
                fmt_scalar(c, &x, p, 0)) {
                return 0;
            }
            if (matrix && (i + 1) % a->cols == 0) {
                strcat(part, "]");
            }
            if (i + 1 == n) {
                strcat(part, "]");
            }
            need = append_part(buf, bufsz, need - 1, part);
            if (!need) {
                return 0;
            }
        }
        return need;
    }
#endif
    if (fmt_scalar(c, v, part, 1)) {
        return 0;
    }
    return append_part(buf, bufsz, 0, part);
}

int rpn_format(const rpn_ctx_t *c, const rpn_value_t *v, char *buf,
               size_t bufsz)
{
    size_t need;

    if (bufsz < RPN_FORMAT_MAX || !buf || !v) {
        return -1;
    }
    need = rpn_format_sized(c, v, buf, bufsz);
    return need && need <= bufsz ? 0 : -1;
}
