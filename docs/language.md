# rpn language reference

Text is a stream of **atoms** separated by white space. Input is case-insensitive. `#` starts a comment that runs to the end of the line. Line breaks do not matter, except for the CLI rules in [Command line](#command-line).

## Atoms

| Atom | Example | Effect |
|---|---|---|
| number | `3` `-2.5e-1` `(1,2)` | pushed on the stack |
| vector (native only) | `[1 2 3]` | one immutable column vector |
| matrix (native only) | `[[1 2][3 4]]` | one immutable rectangular matrix |
| command | `+` `swap` `sqrt` | runs on the stack |
| command + group | `store { x }` `goto { loop }` | one atom: the command reads its group |
| variable name | `x` | pushes the value of `x` |
| function name | `hyp` | calls the function |

**Rule:** what is written in the text goes in `{ }` after its command. What is computed comes from the stack.

| Written | Computed |
|---|---|
| `store { x }` | `10 3 /` |
| `setflag { 3 }` | `4 fix` |
| `goto { loop }` | `100 steplimit` |

`{` and `}` are always their own tokens, so `goto{loop}` works. A group may span lines.

## Numbers

| Kind | Form | Examples | Note |
|---|---|---|---|
| int | `[+-]digits` | `42` `-7` | exact, `long`; overflow is an error |
| real | digits with `.` or `e` | `2.5` `.5` `5.` `1e3` | double |
| complex | `(re,im)` | `(1,2)` `(1.5,-2)` | no spaces |

Arithmetic promotes **int → real → complex**. A complex result is never demoted on its own: use `demote`.
Integer division stays an int when it is exact: `6 3 /` is `2`, `7 2 /` is `3.5`.

## Stack

Grows up to a maximum (default 100, `-s N` on the command line). There is no register duplication on drop. Overflow and underflow are errors, and a failing command leaves the stack unchanged. `lastx` returns the top value from before the last arithmetic command.

| Command | Alias | Effect (top on the right) |
|---|---|---|
| `dup` | `enter` | `a` → `a a` |
| `drop` | | `a` → |
| `swap` | `x<>y` | `a b` → `b a` |
| `rolldown` | `rdn` | `a b c d` → `d a b c` |
| `rollup` | `rup` | `a b c d` → `b c d a` |
| `clear` | `clx` | empties the stack |
| `lastx` | | pushes the input saved by the last successful command that updates `lastx` |

## Arithmetic

| Command | Alias | Stack effect | Note |
|---|---|---|---|
| `+` `-` `*` `/` | | `y x` → `y op x` | `/` by zero is an error |
| `mod` | | `y x` → `y mod x` | result has the sign of `x`: `-7 3 mod` is `2` |
| `pow` | `y^x` | `y x` → `y^x` | int when exact |
| `percent` | `%` | `y x` → `y`, `x% of y` | keeps `y`: `200 15 percent` leaves `200 30` |
| `neg` | `chs` | `x` → `-x` | |
| `inv` | `1/x` | `x` → `1/x` | |
| `abs` | | `x` → `abs(x)` | modulus of a complex number |
| `sq` | `x^2` | `x` → `x²` | |
| `sqrt` | | `x` → `√x` | `-1 sqrt` is `(0.0,1.0)` unless `strict` |

## Vectors

The syntax and commands in this section are native only. On DOS and CP/M-86,
brackets have no special meaning and names such as `vector` and `dot` remain
available for user variables and functions.

Brackets delimit a nonempty sequence of numeric literals. They are tokens
even without adjacent spaces. A literal can span lines and counts as one
atom for conditional skipping. Functions store the tokens and construct
the vector each time they run. An unfinished or malformed literal leaves
no elements on the stack.

If a physical or joined line exceeds the CLI limit during a literal,
the CLI discards the whole literal through the line containing its closing
bracket. Earlier stack entries survive. Resume on the following line.

Integers become reals. A single complex item makes every element complex.
The default display omits the scalar `.0` suffix inside vectors. Automatic
echo shows at most 79 characters, ending in `...` on truncation. Use `p`
or `view` to request the full value.

| Input | Result |
|---|---|
| `1 2 3 3 vector` | `[1 2 3]` in stack order |
| `[1 2 3] unpack` | `1.0 2.0 3.0 3` with integer length on top |
| `[5 7 9] 0 at` | `5.0` using zero-based indexing |
| `[5 7 9] rows`, `cols`, `size` | integer 3, 1 or 3 respectively |
| `[1 2] [3 4] +` | `[4 6]`. Subtraction also works element by element |
| `[1 2] dup 2 *` | `[1 2] [2 4]`. Scalar multiplication works in either order |
| `[2 4] 2 /` | `[1 2]`. The divisor must be a nonzero scalar |
| `[1 2 3] [4 5 6] dot` | `32.0`. Two vectors with `*` give the same result |
| `[(1,2) 3] dup dot` | `(14.0,0.0)`. The dot product conjugates the left operand |
| `[1 0 0] [0 1 0] cross` | `[0 0 1]`. Requires two three-element vectors, without conjugation |
| `[(3,4) 12] norm` | `13.0`, the Euclidean length |

The element limit defaults to 1,024 per vector, independent of stack depth.
`unpack` needs enough space for every element and the count. Invalid lengths,
mismatched dimensions and out-of-range indices give a bad argument error.
Unsupported operand types give a type error. An operation that fails preserves
its operands, affected bindings and `lastx`.

Arithmetic, `dot`, `cross` and `norm` save the old top in `lastx`. Construction,
access, unpacking and variable updates leave `lastx` alone. Storage arithmetic
uses the variable as the left operand. Replacing a binding leaves all existing
copies unchanged.

## Matrices

The native calculator reads a matrix as a sequence of nonempty rows in
brackets. Rows must have equal length. The entire matrix counts as one
atom and can span lines. `[[5]]` is a 1×1 matrix, while `[5]` is a vector.
The same real and complex promotion rules and 1,024-element default limit
apply to both.

| Input | Result |
|---|---|
| `1 2 3 4 5 6 2 3 matrix` | `[[1 2 3][4 5 6]]` |
| `[[1 2 3][4 5 6]] size` | Two integers, 2 then 3. Use `rows` or `cols` for one dimension |
| `[[1 2 3][4 5 6]] 1 2 at` | `6.0` using zero-based row and column |
| `[[1 2][3 4]] unpack` | `1.0 2.0 3.0 4.0 2 2` in row-major order. Follow with `matrix` to reconstruct |
| `[1 2] transpose` | `[[1 2]]` |
| `[[1 2 3][4 5 6]] transpose` | `[[1 4][2 5][3 6]]` |
| `2 identity` | `[[1 0][0 1]]` |
| `[[3 0][0 4]] norm` | `5.0`, the Frobenius norm |
| `[[1 2][3 4]] [[5][6]] *` | `[[17][39]]`, a two-row matrix |
| `[[1 2][3 4]] [5 6] *` | `[17 39]`, a column vector |
| `[1 2] [[3 4]] *` | `[[3 4][6 8]]`, an outer product |
| `[[0 2][1 3]] det` | `-2.0` |
| `[[0 2][1 3]] inverse` | `[[-1.5 1][0.5 0]]` |
| `[[0 2][1 3]] [4 7] solve` | `[1 2]`, the solution of `A x = b` |

Use `+` or `-` with two matrices of the same shape. A scalar can multiply
on either side or divide a matrix from the right. For products involving a
matrix, the left column count must match the right row count. A vector
on the left has one column and therefore requires a one-row matrix on the
right. Matrix multiplication and transpose preserve complex signs without
conjugation. Only the vector inner product conjugates the first factor.

`det`, `inverse` and `solve` require a square matrix. `solve` takes one
vector with the same row count. Incompatible dimensions give a bad
argument error. All three commands report a domain error when elimination
detects a singular matrix.

**Numerical limits.** The solver uses partial pivoting and checks each
pivot against estimated cancellation error. Ill-conditioned systems can
still lose accuracy. Elimination multipliers and complex determinants keep
separate binary exponents for the real and imaginary parts. For very small
multipliers, the solver can scale the receiving equation up to protect its
right-hand side. It retries overflowing row updates after scaling down.
It reports real overflow if scaling would lose data or the result exceeds
the supported range. See the
[numerical regression cases](vectest.md#numerical-regression-cases).

`transpose`, `det`, `inverse` and `solve` save the previous top in `lastx`
on success. For `solve` this is the right-hand side. As with vectors,
errors preserve all operands and the prior `lastx`.

## Functions

| Group | Commands |
|---|---|
| exponential, log | `exp` (`e^x`) `ln` `log` `log2` `ln1p` (`ln1+x`) `expm1` (`e^x-1`) `pow10` (`10^x`) `pow2` |
| trigonometric | `sin` `cos` `tan` `asin` `acos` `atan` `atan2` |
| hyperbolic | `sinh` `cosh` `tanh` `asinh` `acosh` `atanh` |
| constants | `pi` `e` |
| rounding | `floor` `ceil` `round` `trunc` `fraction` (`frac`) |
| complex | `re` `im` `conj` `arg` `complex` `polar` (`->pol`) `rect` (`->rec`) `demote` |

Each takes one value, except the constants (none) and these:

| Command | Stack effect |
|---|---|
| `atan2` | `y x` → `atan2(y, x)` |
| `complex` | `re im` → `(re,im)` |
| `polar` (`->pol`) | `y x` → `θ r` (the magnitude `r` ends on top) |
| `rect` (`->rec`) | `θ r` → `y x` (`x` ends on top) |

A real argument outside the real domain gives a complex result (`2 asin`), or a **domain error** in `strict` mode.

### Element-wise functions

On native builds, the one-argument functions above and `neg`, `inv`, `abs`,
`sq` and `sqrt` act on every element of a vector or matrix. The result
keeps the input shape. The scalar rules for angles and domains apply to
each input independently.

| Input | Result |
|---|---|
| `degrees [0 90 180 270] sin` | `[0 1 0 -1]` |
| `lenient [4 -1] sqrt` | `[(2,0) (0,1)]` |
| `strict [4 -1] sqrt` | Domain error. The stack still holds `[4 -1]` |
| `[(3,4) (0,2)] abs` | `[5 2]` |
| `[[1 2][4 8]] inv` | `[[1 0.5][0.25 0.125]]` |
| `[[1 2][3 4]] sq` | `[[1 4][9 16]]` |

Use `inverse` for the matrix inverse and `dup *` for a matrix product
with itself. For a vector, `dup *` gives the inner product.

Any complex result promotes the entire output to complex. Otherwise the
output is real, including integer rounding results. Rounding requires real
elements. Use `demote` to convert a complex array to real when every
imaginary part is zero.

Success saves the whole input in `lastx`. If any element fails, the command
leaves the input and the previous `lastx` intact.

## Modes

| Command | Alias | Effect |
|---|---|---|
| `radians` `degrees` `grads` | `rad` `deg` `grad` | angle unit for real arguments of `sin` `cos` `tan` and real results of `asin` `acos` `atan` `atan2` `arg` `polar`. Complex values are always in radians |
| `fix n` `sci n` `eng n` | | display reals with `n` digits (`n` on the stack) |
| `all` | | default: 12 significant digits |
| `strict` `lenient` | | domain errors instead of complex results, or back |

Ints are never affected by the display mode.

## Tests

A test never changes the stack. When it is **false**, the next atom is skipped, together with its group.

| Test | True when |
|---|---|
| `x=0?` `x!=0?` `x<0?` `x>0?` `x<=0?` `x>=0?` | top compared with 0 |
| `x=y?` `x!=y?` `x<y?` `x>y?` `x<=y?` `x>=y?` | top (`x`) compared with level 1 (`y`) |
| `real?` `complex?` | top is an int or a real / a complex |
| `integer?` | top is an int, or a real with no fraction |
| `flag-set? { n }` `flag-clear? { n }` | flag `n` (0 to 31); aliases `fs?` `fc?` |

Only `=` and `!=` accept complex operands.

On native builds, `real?`, `complex?` and `integer?` all return false for
an array. To test an element, extract it with `at` first. Comparisons such
as `x=0?` and `x=y?` give a type error for array operands.

```
x=0?  goto { done }   # jumps only when x is 0
```

Because the tested value stays on the stack, **each path must drop it** (see `examples/`).

## Variables and flags

Names: `[a-z][a-z0-9_]*`, not a command word, not a function name.

| Command | Alias | Effect |
|---|---|---|
| `store { x }` | `sto` | pops the top into `x` |
| `recall { x }` | `rcl` | pushes `x` (same as writing `x`) |
| `store+ { x }` `store- { x }` `store* { x }` `store/ { x }` | `sto+` `sto-` `sto*` `sto/` | `x = x op top`, pops the top |
| `view { x }` | | prints `x = value` |
| `clearvars` | | deletes all variables |
| `setflag { n }` `clearflag { n }` | `sf` `cf` | flag `n`, 0 to 31 |
| `decrement-skip-zero { x }` | `dse` | `x = x - step`; skips the next atom if `x <= final` |
| `increment-skip-greater { x }` | `isg` | `x = x + step`; skips the next atom if `x > final` |

Loop counters use the HP-42S form `ccc.fffii`: counter, final value, step (`00` means 1). An int is a counter with final value 0 and step 1.

## Programs, labels and calls

| Command | Alias | Effect |
|---|---|---|
| `program { … }` | | stores the body; nothing runs while it is entered |
| `label { name }` | `lbl` | marks a place |
| `goto { name }` | `gto` | jumps to the label |
| `execute { name }` | `xeq` | calls the label as a subroutine |
| `return` | `rtn` | back to the caller; at the top of a run, ends it |
| `stop` | | ends the run |
| `list` | | prints the stored programs and functions as source (canonical words, aliases expanded); redirect it to a file and run that file again with `-l` |
| `clearprogram` | `clp` | deletes all programs and functions |
| `steplimit` | | `n` → sets the step limit (default 1 000 000 tokens) |
| `calllimit` | | `n` → sets the call depth limit (default 256) |

At the top level, `goto` and `execute` both **start a run** at the label. A run ends at `return`, `stop`, an error, a limit, or the end of the program text. A program body ends with an implicit `return`. `label`, `return` and `stop` outside a run are *not valid here*.

## Functions and locals

```
function { hyp
  local { a b }
  a sq b sq + sqrt
}
3 4 hyp                       # 5
```

| Item | Rule |
|---|---|
| `function { name body }` | defines a function; call it by writing `name` |
| `local { a b c }` | pops the stack into named locals; **the last name gets the top**: `1 2 3 local { a b c }` gives `a=1 b=2 c=3` |
| `local` on an existing local | overwrites it: `b a b + local { a b }` is a parallel assignment |
| `local` stack underflow | an error; the stack is unchanged |
| end of the function | `}` or `return` returns; locals are released |
| a call | has its own locals; a callee cannot see its caller's locals |
| `local` | valid only inside a function |
| name | not a command, not an existing function, not a global variable |
| redefinition | an error; `clearprogram` first |

**Locals and `store`.** Inside a function a name resolves to a local first, then to a global. `store { n }` updates a local named `n` if there is one. Otherwise it creates or updates a **global**. So: use `local` for the first binding of a name, then `store` (or `store+` …) for later updates.

**Label scope.**

| Label defined | Visible from |
|---|---|
| outside any function | global code only |
| inside `function { }` | that function only |

`goto` or `execute` towards a label in another scope is a **scope error**. The same label name may exist in different scopes. `execute { label }` inside a function is a plain call that shares the function's locals and scope.

## Command line

| Item | Rule |
|---|---|
| echo | prints the top of a nonempty stack after a line of immediate input. Echo waits for a complete array literal and is suppressed during program, function and group entry. Long values end in `...` at 79 characters. Use `p` for the full value |
| `p` | `p` or `0 p` top; `n p` level `n`; `a b p` levels `a` to `b`; `* p` all levels. The numbers before `p` are consumed. Not allowed inside a program or function |
| continuation | a standalone final word `_` joins the next line. A physical line is at most 256 characters, a joined line 4096 |
| end of source | EOF or Ctrl-Z ends the source. A final partial line runs. An unfinished continuation, group, array literal or definition is diagnosed and discarded |
| `exit` `quit` | top-level CLI commands. A false test skips the command. `exit` takes its status from the stack (0 to 255), and `quit` uses the normal success or error status |

| Option | Effect |
|---|---|
| `-h` `-v` | help, version |
| `-q` | no echo |
| `-s N` | maximum stack depth (default 100) |
| `-l file` | load a file silently, then carry on |
| `-x file` | run a file, then stop (stdin is not read) |
| `file …` | run the files in order. With no file, or `-`, read standard input |

## Errors

Reported as `rpn: line N: message (what)`. A failing primitive preserves
its operands. Earlier commands keep their effects, including commands in
a called function. The CLI drops the rest of the line.

| Message | Cause |
|---|---|
| out of memory | the host allocator failed |
| stack overflow | beyond the stack maximum |
| stack underflow | not enough values |
| division by zero | `/`, `mod`, `inv`, `0^-n` |
| integer overflow | an int result does not fit a `long` |
| real overflow | a literal, intermediate calculation or result exceeds the real range |
| domain error | argument outside the domain (`strict`), `tan` of an odd quarter turn, a limit below 1, detected singular matrix |
| wrong value type | for example ordering complex numbers, `2.5 steplimit` |
| bad argument | wrong group shape, flag out of range, ragged matrix, incompatible dimensions, invalid index or array over the element limit |
| unknown command | not a number, command, variable or function |
| token too long | more than 64 characters |
| invalid name | not a valid variable, function or label name |
| undefined name | no such variable or label |
| duplicate name | a label, a local or a function defined twice |
| not valid here | for example `return` outside a run, `local` outside a function, a block inside a block |
| call depth exceeded | calls nested beyond `calllimit` |
| step limit exceeded | a run longer than `steplimit` |
| label out of scope | the label exists, but in another scope |

**Group shape errors** (all *bad argument*): a missing group (`store x`), an empty group (`store { }`), a second item in a one-item group (`store { a b }`).
