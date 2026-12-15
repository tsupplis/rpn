# librpn API

ANSI C89, no global state. The host supplies memory, output and error reporting. Include `rpn.h`, link `librpn.a`.

Use `#if RPN_HAS_ARRAYS` around host code that uses vectors or matrices. The public
header sets this to 1 for native builds and 0 for the Aztec DOS and CP/M-86
libraries. Both scalar builds reserve the vector and matrix tag numbers,
reject either tag on push with `RPN_E_TYPE` and omit the array API.

```c
rpn_env_t env;                        /* filled in by the host */
rpn_ctx_t *c = rpn_new(&env);
if (rpn_exec(c, "3 4 + 2 *") == RPN_OK) {
    rpn_value_t v;
    char buf[RPN_FORMAT_MAX];
    rpn_peek(c, 0, &v);
    rpn_format(c, &v, buf, sizeof buf);   /* "14" */
}
rpn_free(c);
```

## Host environment

`rpn_env_t` is copied by `rpn_new`. Every function receives `user`.

| Member | Required | Called for |
|---|---|---|
| `alloc(user, size)` | yes | all storage; return `NULL` on failure |
| `release(user, ptr)` | yes | freeing what `alloc` returned |
| `out(user, text)` | no | commands that print (`view`) |
| `error(user, code, message)` | no | once per failed execution or unfinished source at `rpn_end_input`, e.g. `stack underflow (swap)` |

## Functions

| Function | Purpose |
|---|---|
| `rpn_new(env)` / `rpn_free(c)` | create / destroy (`NULL` is allowed for free) |
| `rpn_exec(c, text)` | run any number of lines; stops at the first error and returns its code |
| `rpn_last_error(c)` / `rpn_last_error_message(c)` | last execution status, also updated when `rpn_end_input` reports an unfinished source |
| `rpn_strerror(code)` | static description of a code |
| `rpn_depth(c)` | number of values on the stack |
| `rpn_peek(c, level, &v)` | copy a scalar or borrow an array at `level` (0 = top). Underflow leaves `v` unchanged |
| `rpn_push(c, &v)` | push a copy. On success the stack acquires an array reference. The caller keeps its ownership |
| `rpn_set_stack_max(c, n)` / `rpn_stack_max(c)` | stack limit (default `RPN_DEFAULT_STACK_MAX`) |
| `rpn_in_program(c)` | 1 during a block, group or array literal |
| `rpn_in_literal(c)` | 1 during an immediate array literal, outside a definition |
| `rpn_cancel_literal(c)` (native only) | discard an open literal after a front-end input error. Return the number of unmatched brackets before the rejected text (0, 1 or 2). A definition remains open |
| `rpn_end_input(c)` | finish a source after its last chunk. An unfinished group, literal or definition is discarded and reported through the error hook |
| `rpn_host_command(c)` | classify a front-end command after its preceding atoms have run. The result directs the host to execute, skip, feed group or literal data, or diagnose a command in a stored body |
| `rpn_value_int` / `_real` / `_complex` | value constructors |
| `rpn_format(c, &v, buf, size)` | format a complete value. Requires at least `RPN_FORMAT_MAX` bytes. An array may need more |
| `rpn_format_sized(c, &v, buf, size)` | required bytes including NUL, or 0 on invalid input or size overflow. Use `NULL, 0` to measure. A short buffer receives a terminated prefix |
| `rpn_parse_number(token, &v)` | 1 number, 0 not a number, -1 not representable |
| `rpn_next_token(&p, buf, size)` | lexer: 1 token, 0 end of text, -1 too long |

## Values

| Tag | Member | Note |
|---|---|---|
| `RPN_T_INT` | `u.i` (`long`) | exact |
| `RPN_T_REAL` | `u.r` (`double`) | finite |
| `RPN_T_COMPLEX` | `u.c.re`, `u.c.im` | printed `(re,im)` |
| `RPN_T_VECTOR` | `u.array` (native only) | opaque immutable column of real or complex elements |
| `RPN_T_MATRIX` | `u.array` (native only) | opaque immutable rectangular matrix, including single rows and columns |

Scalars are self-contained copies and can outlive the calculator.

### Array API (native only)

Arrays belong to one calculator. Keep its allocator callbacks and user data alive
through `rpn_free`. **Release every host-owned array before freeing the
calculator.** Plain C assignment copies the handle without retaining it.

| Function | Contract |
|---|---|
| `rpn_value_vector(c, n, items, &v)` | copy `n` finite scalars into an owned vector. Integers become real. Any complex item promotes the entire vector |
| `rpn_value_matrix(c, rows, cols, items, &v)` | copy a nonempty rectangle of finite scalars in row-major order. Promotion is the same as for vectors |
| `rpn_value_retain(c, &v, &owned)` | acquire another owner from a live value. Retaining or pushing a foreign array returns `RPN_E_BAD_ARG` |
| `rpn_value_release(&owned)` | drop one owner and reset it to integer zero |
| `rpn_array_shape(&v, &rows, &cols, &type)` | return row count, column count and element tag. Vectors have one column |
| `rpn_array_at(&v, i, j, &x)` | copy the scalar at zero-based row `i` and column `j`. Use column 0 for vectors |
| `rpn_set_array_max(c, n)` / `rpn_array_max(c)` | set or read the positive per-array limit for new values. Existing values are unchanged |

Use distinct output storage holding no owned reference. An array borrowed
from `rpn_peek` expires on the next stack change or context destruction.
Never release a borrow. To preserve a value across a stack change, retain
it first. This example assumes a vector is already on the stack.

```c
rpn_value_t borrowed, saved, first;
if (rpn_peek(c, 0, &borrowed) == RPN_OK &&
    borrowed.tag == RPN_T_VECTOR &&
    rpn_value_retain(c, &borrowed, &saved) == RPN_OK) {
    rpn_exec(c, "clear");
    rpn_array_at(&saved, 0, 0, &first);
    rpn_value_release(&saved);
}
```

When `rpn_exec` applies an [element-wise function](language.md#element-wise-functions),
it replaces one stack entry with a new array of the same shape. A retained
input stays valid. Check the result with `rpn_array_shape` because its
element type can change. If an element or allocation fails, the command
preserves the input and the previous `lastx`.

### Formatting arrays

The default format drops the trailing `.0` on whole numbers inside arrays.
The CLI's 79-character echo limit applies only to automatic display.
To format a complete array in a host, measure with
`rpn_format_sized(c, &v, NULL, 0)`. A nonzero result includes space for
the terminator. Pass a buffer of that size to the same function, keeping
the value and display mode unchanged between calls.

## Limits

| Constant | Value | Meaning |
|---|---|---|
| `RPN_MAX_TOKEN` | 64 | longest token; buffers need one more byte |
| `RPN_DEFAULT_STACK_MAX` | 100 | stack depth until changed |
| `RPN_DEFAULT_ARRAY_MAX` (native only) | 1024 | elements per new array, independent of stack depth and subject to available memory |
| `RPN_DEFAULT_STEP_LIMIT` | 1000000 | tokens per run (`steplimit` changes it) |
| `RPN_DEFAULT_CALL_LIMIT` | 256 | nested calls (`calllimit` changes it) |
| `RPN_FORMAT_MAX` | 96 | minimum buffer for `rpn_format`, sufficient for every scalar |

## Error codes

`RPN_OK` is 0. Operations completed before an error keep their effects, including operations inside a called program. The failing primitive preserves its operands.

| Code | Meaning |
|---|---|
| `RPN_E_NOMEM` | `alloc` returned `NULL` |
| `RPN_E_STACK_OVERFLOW` / `_UNDERFLOW` | beyond the maximum / too few values |
| `RPN_E_DIV_ZERO` | division, `mod`, `inv` or `0^-n` by zero |
| `RPN_E_INT_OVERFLOW` / `RPN_E_REAL_OVERFLOW` | result does not fit |
| `RPN_E_DOMAIN` | argument outside the domain or a singular matrix detected by `det`, `inverse` or `solve` |
| `RPN_E_TYPE` | wrong value type |
| `RPN_E_BAD_ARG` | invalid argument, group shape, array size, index or dimensions, or an array owned by a different calculator on push or retain |
| `RPN_E_UNKNOWN_CMD` / `RPN_E_TOKEN_TOO_LONG` | bad token |
| `RPN_E_BAD_NAME` / `RPN_E_UNDEFINED` / `RPN_E_DUPLICATE` | names, labels, locals and functions |
| `RPN_E_PROGRAM` | not valid here |
| `RPN_E_CALL_DEPTH` / `RPN_E_STEP_LIMIT` | run limits |
| `RPN_E_SCOPE` | label exists in another scope |

## Not in the library

Line editing, `_` continuation, the 256-character line limit, the echo and the `p` pseudo-operator belong to the CLI (`main.c`).
