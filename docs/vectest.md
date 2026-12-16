# Vector and matrix delivery plan

Follow the [design](vector.md) in four stages. Each row below is a separate
testable change. Keep the existing calculator usable at every stage.
Run array tests on native builds. DOS and CP/M-86 share the scalar tests
and have a separate [scalar-only scenario](../tests/aztec/scalar.rpn).

1. Write the expected result by hand. Use `tests/unit.c` for types, values,
   lifetimes and failures. Use `tests/cases` for CLI output and exit status.
2. Run the new test against the preceding build. For new behaviour, confirm
   that it fails for the expected reason. For changes that preserve behaviour,
   establish a passing baseline first.
3. Implement the smallest change that passes. Run the related cases, then
   the regression checks below. Refactor only with passing tests.

Stacks below read bottom to top. The CLI's `* p` prints in the opposite order.
Check the tag and shape separately from the formatted text. Use exact results
for integers and the existing `near` comparison for floating-point components.

## 1. Ownership with scalar values

| Test first | Expected result | Delivery |
|---|---|---|
| [ownbase.rpn](../tests/cases/ownbase.rpn) with [expected output](../tests/cases/ownbase.rsp) | After growth and rotation the top three levels print `(8.0,9.0)`, `7`, `(8.0,9.0)`. The old copy, recalled sum and `lastx` survive `clearvars`. Nested calls leave `12 9`. | Scalar baseline in the existing CLI harness. |
| Copy and move int, real and complex values, including self-assignment, replacement and dropping the moved-from value. | Copies stay independent. Moves leave the source empty. Self-assignment preserves the value. No scalar operation needs element storage. | Define initialization and replacement contracts in `intern.h`. Implement the three value helpers in `value.c`. |
| `8 3 - drop 9 store { a } 0 store/ { a }`, then `a lastx` in a second call. | Division by zero leaves `0` on the stack, `a = 9` and `lastx = 3`. The second call leaves `0 9 3`. | Audit replacement and cleanup in `stack.c`, `ctx.c`, `arith.c`, `mathfn.c` and `vars.c`. |
| Rebind locals, return explicitly and implicitly, stop, fail a nested call, hit each run limit and fail growth of the locals table. Then call a known good function. | No stale locals. Caller bindings survive a normal return. A failed `local` keeps its operands. The calculator remains usable. | Audit local binding and unwinding in `vars.c` and `prog.c`. |

Settle the [C API contracts](vector.md#public-api-and-lifetime) before stage 2.
Keep the reserved tags rejected through stage 1. Scalar tests cannot prove that
reference counting works. Repeat the ownership cases with arrays in stage 2
and again with matrices in stage 3.

## 2. Vectors

| Test first | Expected result | Delivery |
|---|---|---|
| Construct a vector in calculator A, change the input buffer, push, release the host copy, peek, retain, clear and read the retained copy. Try pushing it into B. | Original data stays readable. B rejects the value without changing either calculator. Release the retained copy before freeing A. Each allocator balances independently. | Opaque immutable storage, host construction, read access, retain/release and a configurable element limit. |
| With spare stack capacity, push a borrowed copy, then `dup` and drop the aliases one by one. Repeat with a full stack. | No element allocation on duplication. Each surviving copy remains readable. Only the final drop frees the block. A failed push acquires no owner. | Stack sharing and lifetime checks with real allocations. |
| Compare `1 2 3 3 vector` with `[1 2 3]`. Try `[1 (2,3)]` and `1 2 3 vector`. | The first two produce the same real 3 × 1 vector. One complex element promotes the entire vector. Underflow preserves all three operands. | Stack constructor, bracket tokens and literal construction. |
| Feed a literal in chunks, at end of input, inside a function and after a false test. Try `1 x=0? [2 3] 4`. | A complete literal is one atom. The skipped case leaves `1 4`. Incomplete or invalid input publishes no partial vector. The next valid input works. | Token engine, program storage, skipping, recovery and CLI echo. |
| Format `[1 2 3]` and a long vector with exact-fit and one-byte-short buffers. Exercise `view`, `p` and automatic echo. | Default text is `[1 2 3]`. Short buffers report failure without overrun. Echo stays on one line with visible elision at the width limit. | Sized formatting and CLI display. |
| `[1 2 3] dup 2 *`, `2 [1 2 3] * lastx`, `[1 2] dup store { a } [3 4] store+ { a } a` | Stacks are `[1 2 3] [2 4 6]`, `[2 4 6] [1 2 3]` and `[1 2] [4 6]`. The saved top depends on operand order. | Scaling, element-wise addition and subtraction, store arithmetic and sharing. |
| `2 [7 8] * drop [4 5] dup store { a } [1] -`, then `a lastx`. Repeat with `store- { a }` in place of `-`. | Both errors are `RPN_E_BAD_ARG`. Both final stacks are `[4 5] [1] [4 5] [7 8]`. | A failing command preserves both operands, the binding and the previous array in `lastx`. |
| `[1 2 3] [4 5 6] dot` and `*` with the same inputs, `[1 0 0] [0 1 0] cross`, `[3 4] norm` | Real `32` for both products, `[0 0 1]` and real `5`. Mismatched vector lengths give `RPN_E_BAD_ARG`. | Vector products and length. |
| Inspect `[5 7 9]`, read first and last, then `unpack` and reconstruct it. Repeat with stack maximum 3. | Rows 3, cols 1. Unpacking gives three reals and integer 3. Overflow preserves the original vector. | Dimensions, indexing and unpacking with capacity reserved before commit. |

### CLI recovery

Start with `7` on the stack. Enter `[1` on one line, `2` followed by 256
spaces on the next, then `3]` and `* p` on separate lines. The CLI reports
an overlong line. The [recovery scenario](../tests/cases/arrline.rpn)
checks that the earlier `7` survives,
no partial array is published, and a fresh literal works. Repeat with a
joined line exceeding 4,096 characters and with a matrix spanning lines.

## 3. Matrices

The [matrix reference](language.md#matrices) records the conventions.
Check `[1 2] [[3 4]] *` against `[[3 4][6 8]]`. Check matrix `size` and
the final two entries of `unpack` in row-count, column-count order.
Use the [CLI scenario](../tests/cases/matrices.rpn) and
[error recovery cases](../tests/cases/materr.rpn) alongside the unit tests.

Use `M = [[1 2 3][4 5 6]]` and `A = [[0 2][1 3]]`. The zero in the
first pivot of A requires a row exchange.

| Test first | Expected result | Delivery |
|---|---|---|
| Compare M with `1 2 3 4 5 6 2 3 matrix`. Read corner elements, unpack and reconstruct. Try `[[1 2][3]]`. | Two rows, three columns, row-major order. Reject a ragged literal without leaving a row on the stack. | Matrix constructors, access, formatting and unpacking. |
| Transpose M and `[1 2 3]`. Add M to itself, subtract M and scale by 2. | `[[1 4][2 5][3 6]]` and the one-row matrix `[[1 2 3]]`. Arithmetic ends at twice M. | Transpose, element-wise arithmetic and scaling. |
| Multiply M by `[[7 8][9 10][11 12]]`, by `[1 0 -1]` and by `3 identity`. Try incompatible inner dimensions. | `[[58 64][139 154]]`, `[-2 -2]`, M and `RPN_E_BAD_ARG` respectively. | Rectangular products, matrix-vector multiplication and identity. |
| Compute the determinant and inverse of A. Solve A with `[4 7]`. Check the answers independently by multiplication. | Determinant −2, inverse `[[-1.5 1][0.5 0]]`, solution `[1 2]`. Products give the identity and the original right-hand side. | Deliver `det`, `solve` and `inverse` one at a time. |
| Repeat with `[[1 2][2 4]]`, a non-square matrix, and a mismatched right-hand side. Compute the norm of `[[3 0][0 4]]`. | Singular operations give `RPN_E_DOMAIN` per the design. Shape errors give `RPN_E_BAD_ARG`. Frobenius norm is 5. | Failure handling and matrix norm. |

Repeat products and solves with complex elements. For example,
`[[(0,1) 0][0 2]] [(0,2) 6] solve` gives `[(2,0) (3,0)]`.

### Numerical regression cases

The dependent-row cases run in `test_dependent_rows`. The dense inverse
test checks the opposite case using a 64×64 matrix whose determinant
is odd. The determinant and large linear system cases run in
`test_matrix_systems`.

| Input | Expected | Before correction |
|---|---|---|
| `[[-9 -7 3][3 3 9][-6 -4 12]] det` | `RPN_E_DOMAIN` | `-8.52651282912e-14` |
| `[[-9 -7 3][3 3 9][-6 -4 12]] inverse` | `RPN_E_DOMAIN` | Returns a matrix |
| `[[-9 -7 3][3 3 9][-6 -4 12]] [0 0 1] solve` | `RPN_E_DOMAIN` | Returns a vector |
| `[[(1e308,1e-30)]] det` | Same complex number as `0 0 at` | `(1e+308,0.0)` |
| `[[1e308 1e308][1e308 -1e308]] [1e308 1e308] solve` | `[1 -0]` | `RPN_E_REAL_OVERFLOW` |

In the first three cases row 3 equals row 1 plus row 2. The right-hand
side in the third case violates that equality. Check both the error and
preservation of the operands and `lastx`. Keep the small, independent
diagonal pivot in `[[1 0][0 1e-30]]` valid. Compare the 1×1 determinant
components exactly because an absolute tolerance could hide the lost
imaginary part. For the last case, dividing both sides by `1e308` gives
an independent check on the solution. Both forms divide a zero residual
by a negative pivot, so the second component prints as `-0`.

For `[[1e200 1e200][1e-200 2e-200]]`, check determinant 1 and solution
`[1 1]` for `[2e200 3e-200]`. Making the columns identical must trigger
a domain error. The unscaled multiplier would underflow to zero. Also
check `[[1e200 0][1e-200 1e300]]` with `[1e200 1e300]`. Its solution is
`[1 1]` and scaling the second row alone would overflow.

With `[[1e308 0 0][1e308 1 0][1e-310 0 1e308]]`, solving for
`[1e308 1e308 1e308]` must give `[1 0 1]`. The tiny third-row entry
must not change the ratio between the first two rows. Repeat with
`5e-324` in place of `1e-310`.

For `[[1e200 1e200][(1,1e-200) 2]]` check the imaginary part of the
determinant individually. The imaginary multiplier is about `1e-400`,
but its contribution to the determinant is `-1`. Scale the tiny imaginary
parts in the solve and inverse checks before comparing them.

## 4. Scalar functions and examples

Start with `neg`, then `sqrt`, then `sin`. For each function, compare every
element with its scalar result, including complex inputs and applicable modes.
Check that `[4 -1] sqrt` promotes the whole result in lenient mode and fails
atomically in strict mode. Check `degrees [0 90] sin` against `[0 1]`.
Repeat with a non-square matrix and a retained alias. Keep unsupported commands
returning a type error. Update the API and language references with each
delivery and run the finished vector and linear-system examples as scenarios.

The [mapping scenario](../tests/cases/map.rpn) checks mode changes, recovery,
reciprocals and squares. The [vector projection](../examples/vecmath.rpn)
and [linear system](../examples/linsolve.rpn) run in the same CLI harness.
Unit tests compare all 35 unary commands with scalar evaluation, including
rounding, real and complex output types, and failure after partial promotion.

## Checks for each delivery

- For each allocating operation, count allocation attempts in a successful
  run. Repeat from identical setup, failing each attempt in turn. On failure
  check the exact error, operand order and contents, bindings and `lastx`.
  Earlier completed commands must survive. Retry and check allocation balance
  after cleanup. Never dereference an expired borrow.
- Accept a representable array at the configured limit. Reject one past it
  and any shape whose element or byte count would overflow `size_t` before
  allocating storage.
- Run targeted checks, related variants and then `make test` under strict C89
  and ASan/UBSan. Include bracketed inputs in the existing fuzz tests.
- Build CP/M-86 and DOS at each stage. Check the [scalar output](../tests/aztec/scalar.rsp)
  in order, then compare shared scenarios under `emu2`. The shared comparison
  preserves output order within each available stream.
  Keep both Aztec libraries free of array modules and both executables
  independent of overlays.
