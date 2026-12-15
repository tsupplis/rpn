/*
 * array.c - construction and read access for immutable arrays.
 * The header and doubles use separate host allocations for C89 alignment.
 * value.c releases both when the final owner drops the value.
 */
#include "intern.h"

int rpn_set_array_max(rpn_ctx_t *c, size_t max)
{
    if (!c || !max || max > (size_t)-1 / sizeof(double)) {
        return RPN_E_BAD_ARG;
    }
    c->array_max = max;
    return RPN_OK;
}

size_t rpn_array_max(const rpn_ctx_t *c)
{
    return c->array_max;
}

int rpn_array_alloc(rpn_ctx_t *c, rpn_tag_t tag, size_t rows, size_t cols,
                    rpn_tag_t type, double *data, rpn_value_t *out)
{
    size_t width = type == RPN_T_COMPLEX ? 2 * sizeof(double) : sizeof(double);
    rpn_array_t *a;
    size_t n;

    if (!rows || !cols || rows > c->array_max / cols) {
        return RPN_E_BAD_ARG;
    }
    n = rows * cols;
    if (n > (size_t)-1 / width) {
        return RPN_E_BAD_ARG;
    }
    a = (rpn_array_t *)c->env.alloc(c->env.user, sizeof *a);
    if (!a) {
        return RPN_E_NOMEM;
    }
    if (!data) {
        data = (double *)c->env.alloc(c->env.user, n * width);
        if (!data) {
            c->env.release(c->env.user, a);
            return RPN_E_NOMEM;
        }
    }
    a->data = data;
    a->owner = c;
    a->refs = 1;
    a->rows = rows;
    a->cols = cols;
    a->type = type;
    out->tag = tag;
    out->u.array = a;
    return RPN_OK;
}

/* Keep real input compact. When the first complex item arrives, widen
 * backwards so no unread real is overwritten. No published data changes. */
int rpn_array_append(rpn_ctx_t *c, const rpn_value_t *v)
{
    size_t n = c->nitems, i;
    int pairs = c->itemtype == RPN_T_COMPLEX;
    int widen = !pairs && v->tag == RPN_T_COMPLEX;
    size_t need = (n + 1) * (pairs || widen ? 2 : 1);
    double *data;
    cx_t z;

    data = (double *)rpn_grow(c, c->items, &c->itemcap, sizeof(double),
                              need, pairs ? 2 * n : n);
    if (!data) {
        return RPN_E_NOMEM;
    }
    c->items = data;
    if (widen) {
        for (i = n; i > 0; i--) {
            data[2 * i - 2] = data[i - 1];
            data[2 * i - 1] = 0.0;
        }
        c->itemtype = RPN_T_COMPLEX;
    }
    rpn_to_cx(v, &z);
    if (pairs || widen) {
        data[2 * n] = z.re;
        data[2 * n + 1] = z.im;
    } else {
        data[n] = z.re;
    }
    return RPN_OK;
}

void rpn_array_get(const rpn_array_t *a, size_t i, cx_t *z)
{
    if (a->type == RPN_T_COMPLEX) {
        z->re = a->data[2 * i];
        z->im = a->data[2 * i + 1];
    } else {
        z->re = a->data[i];
        z->im = 0.0;
    }
}

void rpn_array_put(rpn_array_t *a, size_t i, const cx_t *z)
{
    if (a->type == RPN_T_COMPLEX) {
        a->data[2 * i] = z->re;
        a->data[2 * i + 1] = z->im;
    } else {
        a->data[i] = z->re;
    }
}

static int from_items(rpn_ctx_t *c, rpn_tag_t tag, size_t rows, size_t cols,
                      const rpn_value_t *items, rpn_value_t *out)
{
    size_t i, n;
    rpn_tag_t type = RPN_T_REAL;
    cx_t z;
    int rc;

    if (!c || !items || !out || !rows || !cols || rows > c->array_max / cols) {
        return RPN_E_BAD_ARG;
    }
    n = rows * cols;
    if (n > (size_t)-1 / sizeof *items) {
        return RPN_E_BAD_ARG;
    }
    for (i = 0; i < n; i++) {
        if (!rpn_is_num(&items[i])) {
            return RPN_E_TYPE;
        }
        if (items[i].tag == RPN_T_COMPLEX) {
            type = RPN_T_COMPLEX;
        }
        rpn_to_cx(&items[i], &z);
        if (!RPN_FINITE(z.re) || !RPN_FINITE(z.im)) {
            return RPN_E_REAL_OVERFLOW;
        }
    }
    rc = rpn_array_alloc(c, tag, rows, cols, type, NULL, out);
    if (rc == RPN_OK) {
        for (i = 0; i < n; i++) {
            rpn_to_cx(&items[i], &z);
            rpn_array_put(out->u.array, i, &z);
        }
    }
    return rc;
}

int rpn_value_vector(rpn_ctx_t *c, size_t n, const rpn_value_t *items,
                     rpn_value_t *out)
{
    return from_items(c, RPN_T_VECTOR, n, 1, items, out);
}

int rpn_value_matrix(rpn_ctx_t *c, size_t rows, size_t cols,
                     const rpn_value_t *items, rpn_value_t *out)
{
    return from_items(c, RPN_T_MATRIX, rows, cols, items, out);
}

int rpn_array_shape(const rpn_value_t *v, size_t *rows, size_t *cols,
                    rpn_tag_t *element_type)
{
    if (!v || !rows || !cols || !element_type) {
        return RPN_E_BAD_ARG;
    }
    if (!rpn_is_array(v) || !v->u.array) {
        return RPN_E_TYPE;
    }
    *rows = v->u.array->rows;
    *cols = v->u.array->cols;
    *element_type = v->u.array->type;
    return RPN_OK;
}

int rpn_array_at(const rpn_value_t *v, size_t row, size_t col,
                 rpn_value_t *out)
{
    cx_t z;

    if (!v || !out || out == v) {
        return RPN_E_BAD_ARG;
    }
    if (!rpn_is_array(v) || !v->u.array) {
        return RPN_E_TYPE;
    }
    if (row >= v->u.array->rows || col >= v->u.array->cols) {
        return RPN_E_BAD_ARG;
    }
    rpn_array_get(v->u.array, row * v->u.array->cols + col, &z);
    if (v->u.array->type == RPN_T_COMPLEX) {
        *out = rpn_value_complex(z.re, z.im);
    } else {
        *out = rpn_value_real(z.re);
    }
    return RPN_OK;
}
