# Design note: vectors and matrices

The four stages cover ownership, vectors, matrices and element-wise functions.
See the [language reference](language.md#vectors), [host API](api.md#values)
and [acceptance tests](vectest.md).

Arrays are native only. Both Aztec targets retain integer, real and complex
scalars in a single executable. Their 64 KiB code segment would otherwise
require overlays as the calculator grows, adding file I/O to math loops.

## What the code already guarantees

| Fact | Where | Consequence |
|---|---|---|
| numeric handlers check the operand tags | `arith.c`, `mathfn.c`, `cond.c` | a handler must explicitly accept arrays before operating on them |
| value ownership is explicit | `value.c`, `intern.h` | copy, move and drop have separate contracts |
| one allocator, supplied by the host | `rpn_env_t` | element storage must use it |
| a failing command leaves the stack unchanged | `rpn_run_cmd` | keep: compute the result first, store last |

## Immutability, ownership, and lifetime

A vector or matrix is **immutable after construction**. Its elements, element type, and dimensions never change. An operation builds a new value and replaces the relevant stack entries or variable binding. Private storage may be filled during construction, but it must be complete and validated before the value is exposed.

For example

```rpn
[1 2 3] dup 2 *
# Stack: [1 2 3] [2 4 6]
```

After `dup`, both entries may share the same block. Multiplication creates a new block; the other entry still holds the original elements.

These are three separate concepts:

| Concept | Rule |
|---|---|
| immutable value | elements and shape do not change after construction |
| mutable binding | a stack slot, variable, or `lastx` may be replaced with another value |
| reference counting | tracks owners of a block and frees it when the last owner releases it |

Reference counting alone does not enforce immutability. The count can change because it is bookkeeping, not part of the mathematical value. Commands must still avoid writing to an existing value's elements. Initially, do not modify even uniquely owned blocks in place; defer that optimization until ownership rules and tests are established.

### Sharing and replacement

`dup`, recall, and `lastx` may retain the same block without copying its elements. `store+ { a }` computes a new value and replaces the binding of `a`; other references to the old value remain valid. If an element-update command is added later, it must likewise produce a replacement array, with its stack effect documented explicitly.

Keep the block representation opaque in the public API. Hosts should use constructors and read accessors rather than writable element pointers or direct access to reference counts.

### Ownership rules

Every API and internal helper handling an array value must distinguish these operations:

| Operation | Meaning |
|---|---|
| borrow | inspect a value without becoming an owner; do not release it or keep it beyond its documented lifetime |
| retain / copy | acquire another owning reference to the same immutable block |
| move | transfer an owning reference and leave the source empty; do not increment the count |
| drop | release an owning reference; free the block when its count reaches zero |

A plain C assignment of `rpn_value_t` does **not** retain its block. Audit assignments by purpose: a temporary borrow, a transfer, and a new owning copy are different operations. Storage relocation and stack permutations transfer existing ownership; they must not accidentally add or remove owners. Helper contracts must specify destination initialization and replacement, and handle self-assignment safely.

The internal helpers in `value.c` take initialized destinations. Integer zero represents an empty owner. Both copy and move replace the destination and preserve it on self-assignment. Move empties its source. Drop empties its argument.

| Site | Ownership |
|---|---|
| Stack push, `dup`, recall, `lastx` command | Copy a borrow into a new stack owner. Stack growth, rolls and swap relocate existing owners. |
| Arithmetic and math | Move a completed result into the stack. Direct scalar conversions in `mathfn.c` check the tag first. |
| `CMD_LASTX` | Copy the old top before calling the handler. On success move the copy into `lastx`, otherwise drop it. |
| Variables and locals | Store copies its input. Storage arithmetic moves the result. A local list reserves space for all new names before moving any operand. |
| Returns, stops, errors and limits | Drop the callee's locals on function return and all remaining locals at the end of a run. Label calls share their caller's bindings. |
| Clears and destruction | Drop the affected owners before releasing their tables. Context destruction also drops `lastx`. |

### Public API and lifetime

**Decided.** An array belongs to its creating calculator. It cannot be pushed into another calculator or outlive its own. The host must release every owned copy before calling `rpn_free`. The creating calculator's allocator and `user` data remain valid through that call. Scalars keep their existing value semantics.

The [array API](api.md#array-api-native-only) is available in native builds.

| API | Contract |
|---|---|
| `rpn_peek` | The array is borrowed. The borrow expires on the next stack change, including replacement or permutation, or when the context is destroyed. Read it or retain a copy first. Never release a borrow. |
| `rpn_push` | Accept a current borrow or owned value from this calculator. Retain on success. Failure leaves ownership unchanged. Reject foreign arrays with `RPN_E_BAD_ARG`. |
| host construction and access | Constructors copy the input and return an owned value. Read accessors return shape, element type and scalar values. Keep the block opaque. |

```c
int rpn_value_vector(rpn_ctx_t *c, size_t n, const rpn_value_t *items,
                     rpn_value_t *out);
int rpn_value_matrix(rpn_ctx_t *c, size_t rows, size_t cols,
                     const rpn_value_t *items, rpn_value_t *out);
int rpn_value_retain(rpn_ctx_t *c, const rpn_value_t *v, rpn_value_t *out);
void rpn_value_release(rpn_value_t *v);
int rpn_array_shape(const rpn_value_t *v, size_t *rows, size_t *cols,
                    rpn_tag_t *element_type);
int rpn_array_at(const rpn_value_t *v, size_t row, size_t col,
                 rpn_value_t *out);
```

Constructors read `n` or `rows * cols` finite scalars in row-major order. C accessors and the calculator's `at` command use zero-based indices. The vector column is 0. Accessors borrow their input. An element read returns an independent scalar.

Output arguments must point to separate writable storage. A value output may be uninitialized and must hold no live ownership. Functions returning a status write outputs only on `RPN_OK`. Retain accepts a live borrow or owner, rejects foreign arrays with `RPN_E_BAD_ARG` and returns an owned copy. Release uses the creating context and resets the value to integer zero.

### Failure guarantees and verification

Validate arguments, allocate temporary storage, and compute the complete result before committing replacements. On failure, release temporary storage and preserve the command's operands, affected variable bindings, and `lastx`. Reserve capacity before committing commands such as `unpack` that produce multiple stack entries.

Earlier successful commands in the same `rpn_exec` call keep their effects, as documented in `docs/api.md`.

Tests must check that aliases retain their original contents after arithmetic or variable replacement, that `lastx` preserves the original value, and that overwrites, clears, function exits, error unwinding, and context destruction release every owner. Inject allocation failures at each allocation point and verify unchanged inputs and balanced allocations/releases. Allocation balance alone does not prove correct aliasing or lifetimes; exercise these cases under the sanitizers too.

## Storage

Vectors and matrices use a reference-counted block. Scalar copies require no allocation or reference counting.

| Option | Idea | Cost |
|---|---|---|
| **A. reference counted block** (selected) | the value holds an opaque pointer, copies increment the count and drops decrement it | every owner must be accounted for |
| B. copy on every copy | deep copy in `dup`, `store`, `recall` | simple, but a 100x100 matrix is copied by each `dup` |
| C. fixed small size inside the value | for example up to 4 elements | no allocation, but a hard limit |

The private header holds the creating context, reference count, row and column counts, element tag and a pointer to a separately allocated `double` buffer. This keeps alignment portable in C89. Each real uses one double and each complex element uses a pair (real then imaginary). The constructor checks element and byte counts before allocation and releases the header if buffer allocation fails. Copy acquires the new reference before dropping a replaced owner, since both may refer to the same block.

Literal input grows a private buffer of doubles. On the first complex item,
the builder expands earlier reals in reverse order to make room for their
imaginary parts. The closing bracket transfers the buffer to the completed
array. This avoids storing both a table of tagged scalars and the finished
data during construction. An interrupted literal releases its buffer.

## Types and promotion

Read the row as the left operand and the column as the right operand.

| Left operand | Scalar | Vector | Matrix |
|---|---|---|---|
| scalar | scalar arithmetic | `*` scales each element | `*` scales each element |
| vector | `*` or `/` scales each element | element-wise `+ -`, `*` is the dot product conjugating the left operand | `*` forms an outer product with a one-row matrix |
| matrix | `*` or `/` scales each element | `*` gives a column vector | element-wise `+ -`, `*` is the matrix product |

Addition and subtraction require the same array tag and dimensions.
Division requires a nonzero scalar divisor. Storage arithmetic follows
the same rules with the stored value on the left.

| Rule | Detail |
|---|---|
| element type | `real` or `complex`; ints are promoted to real inside a vector or matrix |
| a vector is a column | `n x 1`; its transpose is `1 x n` and is a matrix |
| size mismatch | `RPN_E_BAD_ARG` |
| `lastx` | keeps the block like any other value |

## Literals and constructors

Braces delimit command groups. Square brackets delimit vector elements
or matrix rows in native builds.

| Form | Value |
|---|---|
| `[ 1 2 3 ]` | vector of 3 |
| `[ [ 1 2 ] [ 3 4 ] ]` | 2 x 2 matrix, row by row |
| `3 vector` | pops 3 values into a vector (last value last) |
| `2 3 matrix` | pops `2 x 3` values into a matrix, row by row |

`[` and `]` are tokens of their own, like `{` and `}`. Inside a program they are stored as tokens and executed as constructors. Matrix rows must be nonempty and have equal lengths.

## Commands across stages 2 and 3

| Command | Effect |
|---|---|
| `dot` | dot product of two vectors |
| `cross` | cross product, 3-vectors |
| `transpose` | `m` → `mᵀ` |
| `det` `inverse` | square matrices, with `RPN_E_DOMAIN` on detected singularity |
| `solve` | `A b` → `x` for `A x = b` |
| `rows` `cols` `size` | dimensions as ints, rows then columns for matrix `size` |
| `at` | `m i j` → element; `v i` → element |
| `identity` | `n` → identity matrix |
| `norm` | vector length, or Frobenius norm of a matrix |
| `unpack` | puts the elements back on the stack, then the size |

Partial pivoting stores the elimination multipliers below the diagonal.
For each pivot, back substitution in the upper triangle estimates how
much cancellation contributed to that pivot. The test uses one extra
row of scratch storage.

On intermediate overflow, the solver rescales a private row by an exact
power of two and retries the update once. Every right-hand side shares
the row scale. The solver checks that scaling is reversible and records
the exponent so `det` can undo the scale. Determinant multiplication
tracks separate binary exponents for the real and imaginary parts to
preserve small components. See the [numerical regression cases](vectest.md#numerical-regression-cases).

## Element-wise functions

Arithmetic and math commands opt into [element-wise evaluation](language.md#element-wise-functions)
with `CMD_UNARY`. A handler may replace one scalar, read the angle and
domain modes and return a status. Commands that change modes, consume
other operands or reduce a whole array have their own handlers.

`rpn_array_map` gives the scalar handler a private stack slot. The first
result selects real or complex storage. If a later result needs complex
storage, the mapper copies the completed prefix once. Each input keeps
its original type throughout evaluation. Only the outer command updates
`lastx` and reports errors.

## Display and tests

| Item | Plan |
|---|---|
| `rpn_format` | `[1 2 3]` for vectors and `[[1 2][3 4]]` for matrices. Use `rpn_format_sized` to measure long values |
| CLI echo | one line, elided at 79 characters |
| tests | allocation balance for every command; results checked by hand against small cases; mismatch and singular cases for every error |
| limits | 1,024 elements per new array by default, configurable via `rpn_set_array_max` |

## Not planned

Sparse matrices, integer or exact-rational matrices, eigenvalues, decompositions beyond what `solve` needs, and higher-rank tensors.

## Order of work

| Step | Content |
|---|---|
| 1 | settle public ownership and lifetime contracts; add retain/release helpers and audit every copy and discard site, with the current types only (no behaviour change) |
| 2 | vector type: literal, `vector`, display, `dot`, element-wise arithmetic |
| 3 | matrix type: literal, `matrix`, product, `transpose`, `det`, `inverse`, `solve` |
| 4 | mapping of the scalar functions; documentation and examples |
