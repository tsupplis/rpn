/* vector.c - commands on immutable column vectors. */
#include "intern.h"

/* The inner product conjugates the left operand, including for '*'. */
int rpn_dot(const rpn_array_t *a, const rpn_array_t *b, rpn_value_t *out)
{
    size_t i;
    cx_t u, v, sum;
    int rc;

    if (a->rows != b->rows) {
        return RPN_E_BAD_ARG;
    }
    cx_set(&sum, 0.0, 0.0);
    for (i = 0; i < a->rows; i++) {
        rpn_array_get(a, i, &u);
        rpn_array_get(b, i, &v);
        u.im = -u.im;
        rc = cx_mul(&u, &u, &v);
        if (rc == RPN_OK) {
            rc = cx_add(&sum, &sum, &u);
        }
        if (rc != RPN_OK) {
            return rc;
        }
    }
    if (a->type == RPN_T_COMPLEX || b->type == RPN_T_COMPLEX) {
        return rpn_ret_cx(out, &sum);
    }
    return rpn_ret_real(out, sum.re);
}

/* Cross product component i uses the two remaining indices in cyclic
 * order. Unlike dot, both factors enter without conjugation. */
static int cross_component(const rpn_array_t *a, const rpn_array_t *b,
                           size_t i, cx_t *z)
{
    size_t j = (i + 1) % 3, k = (i + 2) % 3;
    cx_t u, v;
    int rc;

    rpn_array_get(a, j, &u);
    rpn_array_get(b, k, &v);
    rc = cx_mul(z, &u, &v);
    if (rc != RPN_OK) {
        return rc;
    }
    rpn_array_get(a, k, &u);
    rpn_array_get(b, j, &v);
    rc = cx_mul(&u, &u, &v);
    return rc == RPN_OK ? cx_sub(z, z, &u) : rc;
}

static int cross(const rpn_array_t *a, const rpn_array_t *b, rpn_value_t *out)
{
    rpn_tag_t type = b->type == RPN_T_COMPLEX ? RPN_T_COMPLEX : a->type;
    rpn_value_t result;
    size_t i;
    cx_t z;
    int rc;

    if (a->rows != 3 || b->rows != 3) {
        return RPN_E_BAD_ARG;
    }
    rc = rpn_array_alloc(a->owner, RPN_T_VECTOR, 3, 1, type, NULL, &result);
    if (rc != RPN_OK) {
        return rc;
    }
    for (i = 0; i < 3; i++) {
        rc = cross_component(a, b, i, &z);
        if (rc != RPN_OK) {
            rpn_val_drop(&result);
            return rc;
        }
        rpn_array_put(result.u.array, i, &z);
    }
    *out = result;
    return RPN_OK;
}

/* Unlike '*', named products require two vectors. */
static int product(rpn_ctx_t *c, int want_cross)
{
    const rpn_value_t *y = &STK_AT(c, 1), *x = &STK_AT(c, 0);
    rpn_value_t result;
    int rc;

    if (y->tag != RPN_T_VECTOR || x->tag != RPN_T_VECTOR) {
        return RPN_E_TYPE;
    }
    rc = want_cross ? cross(y->u.array, x->u.array, &result) :
                      rpn_dot(y->u.array, x->u.array, &result);
    if (rc == RPN_OK) {
        rpn_stk_drop(c, 1);
        rpn_val_move(&STK_AT(c, 0), &result);
    }
    return rc;
}

static int c_dot(rpn_ctx_t *c)   { return product(c, 0); }
static int c_cross(rpn_ctx_t *c) { return product(c, 1); }

const rpn_cmd_t rpn_vector_cmds[] = {
    { "dot",   NULL, 2, CMD_LASTX, c_dot   },
    { "cross", NULL, 2, CMD_LASTX, c_cross },
    { NULL,    NULL, 0, 0,         NULL    }
};
