/* arrmath.c - arithmetic on immutable arrays. */
#include "intern.h"

/* Choose storage from the first result. A later complex result widens
 * the completed prefix once, without changing how we read the input. */
static int map_put(const rpn_value_t *input, rpn_value_t *result, size_t i,
                   const rpn_value_t *item)
{
    const rpn_array_t *a = input->u.array;
    rpn_tag_t type = item->tag == RPN_T_COMPLEX ? RPN_T_COMPLEX : RPN_T_REAL;
    rpn_value_t next;
    size_t j;
    cx_t z;
    int rc;

    if (i == 0 || (type == RPN_T_COMPLEX && result->u.array->type == RPN_T_REAL)) {
        rc = rpn_array_alloc(a->owner, input->tag, a->rows, a->cols, type, NULL, &next);
        if (rc != RPN_OK) {
            return rc;
        }
        for (j = 0; j < i; j++) {
            rpn_array_get(result->u.array, j, &z);
            rpn_array_put(next.u.array, j, &z);
        }
        rpn_val_move(result, &next);
    }
    rpn_to_cx(item, &z);
    rpn_array_put(result->u.array, i, &z);
    return RPN_OK;
}

int rpn_array_map(rpn_ctx_t *c, rpn_handler_t fn)
{
    rpn_value_t *input = &STK_AT(c, 0);
    const rpn_array_t *a = input->u.array;
    rpn_value_t item, result = rpn_value_int(0L);
    rpn_ctx_t scalar = {0};
    size_t i;
    int rc;

    /* Give the scalar handler a private stack slot. The outer command
     * alone owns LASTX, error reporting and the caller's stack. */
    scalar.stack = &item;
    scalar.depth = scalar.cap = scalar.max = 1;
    scalar.angle = c->angle;
    scalar.strict = c->strict;
    for (i = 0; i < a->rows * a->cols; i++) {
        rc = rpn_array_at(input, i / a->cols, i % a->cols, &item);
        if (rc == RPN_OK) {
            rc = fn(&scalar);
        }
        if (rc == RPN_OK) {
            rc = map_put(input, &result, i, &item);
        }
        if (rc != RPN_OK) {
            rpn_val_drop(&result);
            return rc;
        }
    }
    rpn_val_move(input, &result);
    return RPN_OK;
}

/* A matrix product uses ordinary multiplication, even for complex data.
 * The right operand determines whether the result is a column vector. */
static int multiply(const rpn_array_t *a, const rpn_array_t *b, rpn_tag_t tag,
                    rpn_value_t *out)
{
    rpn_tag_t type = b->type == RPN_T_COMPLEX ? RPN_T_COMPLEX : a->type;
    rpn_value_t result;
    size_t i, j, k;
    cx_t u, v, sum;
    int rc;

    if (a->cols != b->rows) {
        return RPN_E_BAD_ARG;
    }
    rc = rpn_array_alloc(a->owner, tag, a->rows, b->cols, type, NULL, &result);
    if (rc != RPN_OK) {
        return rc;
    }
    for (i = 0; i < a->rows; i++) {
        for (j = 0; j < b->cols; j++) {
            cx_set(&sum, 0.0, 0.0);
            for (k = 0; k < a->cols; k++) {
                rpn_array_get(a, i * a->cols + k, &u);
                rpn_array_get(b, k * b->cols + j, &v);
                rc = cx_mul(&u, &u, &v);
                if (rc == RPN_OK) {
                    rc = cx_add(&sum, &sum, &u);
                }
                if (rc != RPN_OK) {
                    rpn_val_drop(&result);
                    return rc;
                }
            }
            rpn_array_put(result.u.array, i * b->cols + j, &sum);
        }
    }
    *out = result;
    return RPN_OK;
}

/* Addition and subtraction take a second array. Scaling takes a scalar.
 * Compute in private storage so overflow never changes an operand. */
static int elementwise(int op, const rpn_value_t *array, const rpn_value_t *rhs,
                       rpn_value_t *out)
{
    const rpn_array_t *a = array->u.array;
    const rpn_array_t *b = rpn_is_array(rhs) ? rhs->u.array : NULL;
    rpn_tag_t type = a->type;
    rpn_value_t result;
    size_t i;
    cx_t u, v, z;
    int rc;

    if (b) {
        if (array->tag != rhs->tag || (op != '+' && op != '-')) {
            return RPN_E_TYPE;
        }
        if (a->rows != b->rows || a->cols != b->cols) {
            return RPN_E_BAD_ARG;
        }
    } else {
        if (!rpn_is_num(rhs) || (op != '*' && op != '/')) {
            return RPN_E_TYPE;
        }
        rpn_to_cx(rhs, &v);
        if (op == '/' && v.re == 0.0 && v.im == 0.0) {
            return RPN_E_DIV_ZERO;
        }
    }
    if ((b ? b->type : rhs->tag) == RPN_T_COMPLEX) {
        type = RPN_T_COMPLEX;
    }
    rc = rpn_array_alloc(a->owner, array->tag, a->rows, a->cols, type, NULL, &result);
    if (rc != RPN_OK) {
        return rc;
    }
    for (i = 0; i < a->rows * a->cols; i++) {
        rpn_array_get(a, i, &u);
        if (b) {
            rpn_array_get(b, i, &v);
        }
        switch (op) {
        case '+': rc = cx_add(&z, &u, &v); break;
        case '-': rc = cx_sub(&z, &u, &v); break;
        case '*': rc = cx_mul(&z, &u, &v); break;
        default:  rc = cx_div(&z, &u, &v); break;
        }
        if (rc != RPN_OK) {
            rpn_val_drop(&result);
            return rc;
        }
        rpn_array_put(result.u.array, i, &z);
    }
    *out = result;
    return RPN_OK;
}

int rpn_array_op(int op, const rpn_value_t *y, const rpn_value_t *x,
                 rpn_value_t *out)
{
    const rpn_array_t *a, *b;

    if (!rpn_is_array(y)) {
        return op == '*' ? elementwise(op, x, y, out) : RPN_E_TYPE;
    }
    if (op != '*' || !rpn_is_array(x)) {
        return elementwise(op, y, x, out);
    }
    a = y->u.array;
    b = x->u.array;
    if (y->tag == RPN_T_VECTOR && x->tag == RPN_T_VECTOR) {
        return rpn_dot(a, b, out);
    }
    return multiply(a, b, x->tag, out);
}
