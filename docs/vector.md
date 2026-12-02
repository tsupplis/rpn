# Design note: vectors and matrices (later stage)

Status: **design only, nothing is implemented.** The tags `RPN_T_VECTOR` and `RPN_T_MATRIX` exist in `rpn.h`; no command produces them and `rpn_push` refuses them with `RPN_E_TYPE`.

## What the code already guarantees

| Fact | Where | Consequence |
|---|---|---|
| every math command starts with `rpn_is_num` | `arith.c`, `mathfn.c`, `cond.c` | a vector or matrix on the stack gives `RPN_E_TYPE` today, never a wrong result |
| values are copied by assignment (`rpn_value_t` is plain data) | `stack.c`, `vars.c` | a value that owns memory needs a new rule: see *Storage* |
| one allocator, supplied by the host | `rpn_env_t` | element storage must use it |
| a failing command leaves the stack unchanged | `rpn_run_cmd` | keep: compute the result first, store last |

## Immutability, ownership, and lifetime

The proposed rule is that a vector or matrix is **immutable after construction**: its elements, element type, and dimensions never change. An operation builds a new value and replaces the relevant stack entries or variable binding. Private storage may be filled during construction, but it must be complete and validated before the value is exposed.

For example (planned syntax):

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

The ownership audit includes stack replacement and clearing, variable overwrites and `clearvars`, local replacement and function unwinding, program errors and limits, `lastx`, temporary results, and context destruction. Retain the old top before an arithmetic handler can release it; replace `lastx` only after success.

### Public API decisions still required

The current scalar API does not define lifetimes for heap-backed values. Resolve and document these contracts before exposing array values:

| API concern | Decision needed |
|---|---|
| `rpn_peek` | borrowed or owning result; if borrowed, exactly which operations invalidate it and how a caller obtains an owned copy |
| `rpn_push` | whether it retains or transfers the input; recommended: retain on success, leaving the caller's ownership unchanged |
| host construction and access | constructor signatures, real/complex element layout, read accessors, and public retain/release operations |
| context boundaries | whether a value can be pushed into another context or outlive its creating context |
| allocator lifetime | which allocator releases a shared block, and how long its callbacks and `user` data must remain valid |

Cross-context sharing and values surviving context destruction must not be assumed safe merely because the block is reference counted. Either prohibit them explicitly or design allocation ownership to support them.

### Failure guarantees and verification

Validate arguments, allocate temporary storage, and compute the complete result before committing replacements. On failure, release temporary storage and preserve the command's operands, affected variable bindings, and `lastx`. Reserve capacity before committing commands such as `unpack` that produce multiple stack entries.

Earlier successful commands in the same `rpn_exec` call keep their effects, as documented in `docs/api.md`.

Tests must check that aliases retain their original contents after arithmetic or variable replacement, that `lastx` preserves the original value, and that overwrites, clears, function exits, error unwinding, and context destruction release every owner. Inject allocation failures at each allocation point and verify unchanged inputs and balanced allocations/releases. Allocation balance alone does not prove correct aliasing or lifetimes; exercise these cases under the sanitizers too.

## Storage

The problem: `rpn_value_t` is copied freely (`dup`, `lastx`, `store`, `recall`, locals, frames). A value that points to heap storage would be freed twice or leak.

| Option | Idea | Cost |
|---|---|---|
| **A. reference counted block** (proposed) | the value holds a pointer to a block `{count, rows, cols, doubles[]}`; copies increment, drops decrement | every place that copies or discards a value must call `retain` / `release` |
| B. copy on every copy | deep copy in `dup`, `store`, `recall` | simple, but a 100x100 matrix is copied by each `dup` |
| C. fixed small size inside the value | for example up to 4 elements | no allocation, but a hard limit |

Proposal: **A**, with ownership operations gathered in three helpers (`rpn_val_copy`, `rpn_val_drop`, `rpn_val_move`). Audit every copy and discard site according to the ownership rules above, including transfers during array growth and stack permutations. The block sketch is conceptual: the real/complex layout and C89-compatible allocation representation still need to be specified.

## Types and promotion

| Operand | With scalar | With vector | With matrix |
|---|---|---|---|
| scalar | as today | scales each element | scales each element |
| vector | scales | element-wise `+ -`; `*` is the dot product | matrix times vector when sizes agree |
| matrix | scales | matrix times vector | `+ -` element-wise, `*` matrix product |

| Rule | Detail |
|---|---|
| element type | `real` or `complex`; ints are promoted to real inside a vector or matrix |
| a vector is a column | `n x 1`; its transpose is `1 x n` and is a matrix |
| size mismatch | `RPN_E_BAD_ARG` |
| `lastx` | keeps the block like any other value |

## Literals and constructors

Braces now mean "text in a group", so vectors and matrices use another bracket. Square brackets are free and mean "a sequence of numbers":

| Form | Value |
|---|---|
| `[ 1 2 3 ]` | vector of 3 |
| `[ [ 1 2 ] [ 3 4 ] ]` | 2 x 2 matrix, row by row |
| `3 vector` | pops 3 values into a vector (last value last) |
| `2 3 matrix` | pops `2 x 3` values into a matrix, row by row |

`[` and `]` would be tokens of their own, like `{` and `}`. Inside a program they are stored as tokens and executed as constructors.

## Planned commands

| Command | Effect |
|---|---|
| `dot` | dot product of two vectors |
| `cross` | cross product, 3-vectors |
| `transpose` | `m` → `mᵀ` |
| `det` `inverse` | square matrices; singular gives `RPN_E_DOMAIN` |
| `solve` | `A b` → `x` for `A x = b` |
| `rows` `cols` `size` | dimensions as ints |
| `at` | `m i j` → element; `v i` → element |
| `identity` | `n` → identity matrix |
| `norm` | vector length, or Frobenius norm of a matrix |
| `unpack` | puts the elements back on the stack, then the size |

Existing one-argument math functions (`sqrt`, `sin`, `neg`, ...) would map over the elements; this is added per function, not all at once.

## Display and tests

| Item | Plan |
|---|---|
| `rpn_format` | `[1 2 3]`, `[[1 2][3 4]]`; the buffer of `RPN_FORMAT_MAX` is too small, so a sized variant is added |
| CLI echo | one line, elided after a width limit |
| tests | allocation balance for every command; results checked by hand against small cases; mismatch and singular cases for every error |
| limits | a maximum element count (configurable), so a script cannot exhaust memory |

## Not planned

Sparse matrices, integer or exact-rational matrices, eigenvalues, decompositions beyond what `solve` needs, and higher-rank tensors.

## Order of work

| Step | Content |
|---|---|
| 1 | settle public ownership and lifetime contracts; add retain/release helpers and audit every copy and discard site, with the current types only (no behaviour change) |
| 2 | vector type: literal, `vector`, display, `dot`, element-wise arithmetic |
| 3 | matrix type: literal, `matrix`, product, `transpose`, `det`, `inverse`, `solve` |
| 4 | mapping of the scalar functions; documentation and examples |
