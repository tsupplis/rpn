/* arrcmd.c - array construction, dimensions, access and rearrangement. */
#include "intern.h"

/* A dimension is positive. An index may also be zero. */
static int integer_arg(const rpn_value_t *v, long minimum, size_t *out)
{
    if (v->tag != RPN_T_INT) {
        return RPN_E_TYPE;
    }
    if (v->u.i < minimum || (unsigned long)v->u.i > (size_t)-1) {
        return RPN_E_BAD_ARG;
    }
    *out = (size_t)v->u.i;
    return RPN_OK;
}

/* The dimensions follow the row-major elements on the stack. */
static int construct(rpn_ctx_t *c, int matrix)
{
    rpn_value_t v;
    const rpn_value_t *items;
    size_t rows, cols = 1, n;
    int rc;

    rc = integer_arg(&STK_AT(c, matrix), 1L, &rows);
    if (rc == RPN_OK && matrix) {
        rc = integer_arg(&STK_AT(c, 0), 1L, &cols);
    }
    if (rc != RPN_OK) {
        return rc;
    }
    if (rows > c->array_max / cols) {
        return RPN_E_BAD_ARG;
    }
    n = rows * cols;
    if (n > c->depth - (matrix ? 2 : 1)) {
        return RPN_E_STACK_UNDERFLOW;
    }
    items = &STK_AT(c, n + matrix);
    rc = matrix ? rpn_value_matrix(c, rows, cols, items, &v) :
                  rpn_value_vector(c, rows, items, &v);
    if (rc == RPN_OK) {
        rpn_stk_drop(c, n + matrix);
        rpn_val_move(&STK_AT(c, 0), &v);
    }
    return rc;
}

static int c_vector(rpn_ctx_t *c) { return construct(c, 0); }
static int c_matrix(rpn_ctx_t *c) { return construct(c, 1); }

static int dimension(rpn_ctx_t *c, int cols)
{
    rpn_value_t *v = &STK_AT(c, 0);
    rpn_value_t result;

    if (!rpn_is_array(v)) {
        return RPN_E_TYPE;
    }
    result = rpn_value_int((long)(cols ? v->u.array->cols : v->u.array->rows));
    rpn_val_move(v, &result);
    return RPN_OK;
}

static int c_rows(rpn_ctx_t *c) { return dimension(c, 0); }
static int c_cols(rpn_ctx_t *c) { return dimension(c, 1); }

static int c_size(rpn_ctx_t *c)
{
    const rpn_value_t *v = &STK_AT(c, 0);
    long cols;
    int rc;

    if (v->tag != RPN_T_MATRIX) {
        return c_rows(c);
    }
    cols = (long)v->u.array->cols;
    rc = rpn_stk_reserve(c, 1);
    if (rc == RPN_OK) {
        c_rows(c);
        c->stack[c->depth++] = rpn_value_int(cols);
    }
    return rc;
}

/* The array itself determines how many index operands are consumed. */
static int c_at(rpn_ctx_t *c)
{
    rpn_value_t x;
    size_t row, col = 0, level = 1;
    int rc;

    if (STK_AT(c, 1).tag == RPN_T_MATRIX) {
        return RPN_E_STACK_UNDERFLOW;
    }
    if (c->depth >= 3 && STK_AT(c, 2).tag == RPN_T_MATRIX &&
        STK_AT(c, 1).tag != RPN_T_VECTOR) {
        level = 2;
    }
    rc = integer_arg(&STK_AT(c, level - 1), 0L, &row);
    if (rc == RPN_OK && level == 2) {
        rc = integer_arg(&STK_AT(c, 0), 0L, &col);
    }
    if (rc == RPN_OK) {
        rc = rpn_array_at(&STK_AT(c, level), row, col, &x);
    }
    if (rc == RPN_OK) {
        rpn_stk_drop(c, level);
        rpn_val_move(&STK_AT(c, 0), &x);
    }
    return rc;
}

static int c_unpack(rpn_ctx_t *c)
{
    rpn_value_t v;
    const rpn_array_t *a;
    size_t row, col;
    int rc;

    v = STK_AT(c, 0);
    if (!rpn_is_array(&v)) {
        return RPN_E_TYPE;
    }
    a = v.u.array;
    rc = rpn_stk_reserve(c, a->rows * a->cols + (v.tag == RPN_T_MATRIX));
    if (rc != RPN_OK) {
        return rc;
    }
    /* Take the original owner before reusing its slot. All writes now fit. */
    c->depth--;
    for (row = 0; row < a->rows; row++) {
        for (col = 0; col < a->cols; col++) {
            rpn_array_at(&v, row, col, &c->stack[c->depth++]);
        }
    }
    c->stack[c->depth++] = rpn_value_int((long)a->rows);
    if (v.tag == RPN_T_MATRIX) {
        c->stack[c->depth++] = rpn_value_int((long)a->cols);
    }
    rpn_val_drop(&v);
    return RPN_OK;
}

static int c_norm(rpn_ctx_t *c)
{
    rpn_value_t *v = &STK_AT(c, 0);
    rpn_value_t result;
    cx_t z;
    size_t i;
    double length = 0.0;
    int rc;

    if (!rpn_is_array(v)) {
        return RPN_E_TYPE;
    }
    for (i = 0; i < v->u.array->rows * v->u.array->cols; i++) {
        rpn_array_get(v->u.array, i, &z);
        length = cx_hypot(length, cx_abs(&z));
    }
    rc = rpn_ret_real(&result, length);
    if (rc == RPN_OK) {
        rpn_val_move(v, &result);
    }
    return rc;
}

/* A transposed column vector becomes a one-row matrix. */
static int c_transpose(rpn_ctx_t *c)
{
    rpn_value_t *v = &STK_AT(c, 0);
    const rpn_array_t *a;
    rpn_value_t result;
    cx_t z;
    size_t i, j;
    int rc;

    if (!rpn_is_array(v)) {
        return RPN_E_TYPE;
    }
    a = v->u.array;
    rc = rpn_array_alloc(c, RPN_T_MATRIX, a->cols, a->rows, a->type, NULL, &result);
    if (rc != RPN_OK) {
        return rc;
    }
    for (i = 0; i < a->rows; i++) {
        for (j = 0; j < a->cols; j++) {
            rpn_array_get(a, i * a->cols + j, &z);
            rpn_array_put(result.u.array, j * a->rows + i, &z);
        }
    }
    rpn_val_move(v, &result);
    return RPN_OK;
}

static int c_identity(rpn_ctx_t *c)
{
    rpn_value_t *v = &STK_AT(c, 0);
    rpn_value_t result;
    size_t i, n;
    int rc = integer_arg(v, 1L, &n);

    if (rc != RPN_OK) {
        return rc;
    }
    rc = rpn_array_alloc(c, RPN_T_MATRIX, n, n, RPN_T_REAL, NULL, &result);
    if (rc != RPN_OK) {
        return rc;
    }
    for (i = 0; i < n * n; i++) {
        result.u.array->data[i] = i / n == i % n ? 1.0 : 0.0;
    }
    rpn_val_move(v, &result);
    return RPN_OK;
}

const rpn_cmd_t rpn_array_cmds[] = {
    { "vector",    NULL, 1, 0,         c_vector    },
    { "matrix",    NULL, 2, 0,         c_matrix    },
    { "identity",  NULL, 1, 0,         c_identity  },
    { "rows",      NULL, 1, 0,         c_rows      },
    { "cols",      NULL, 1, 0,         c_cols      },
    { "size",      NULL, 1, 0,         c_size      },
    { "at",        NULL, 2, 0,         c_at        },
    { "unpack",    NULL, 1, 0,         c_unpack    },
    { "transpose", NULL, 1, CMD_LASTX, c_transpose },
    { "norm",      NULL, 1, CMD_LASTX, c_norm      },
    { NULL,        NULL, 0, 0,         NULL        }
};
