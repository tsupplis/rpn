# rpn

A small RPN calculator and programming language written in C.

- Interactive command-line REPL and script execution
- Integer, real, and complex arithmetic
- Real and complex vectors and matrices, products and linear systems (native only)
- Stack operations, variables, functions, and control flow
- Embeddable C library (`librpn`)

The DOS and CP/M-86 builds each ship as a single executable. They support
integer, real and complex scalars. The [native build](docs/build.md) also supports
[matrices](docs/language.md#matrices). For example, `[[0 2][1 3]] [4 7] solve`
returns `[1 2]`. The [vector example](examples/vecmath.rpn) projects a force
onto an axis and applies `sin` to a list of angles. The [linear system
example](examples/linsolve.rpn) checks its solution by multiplication.

## Documentation

- [Language reference](docs/language.md) including [vectors](docs/language.md#vectors),
  [matrices](docs/language.md#matrices) and [element-wise functions](docs/language.md#element-wise-functions)
- [Embedding librpn](docs/api.md) and [array ownership](docs/api.md#array-api-native-only)
- [Builds and tests](docs/build.md) and [runnable examples](examples/README.md)
- [Array design](docs/vector.md) and [acceptance tests](docs/vectest.md)

## Example

The [GCD example](examples/gcd.rpn) uses Euclid's algorithm:

```rpn
function { gcd
  local { a b }
  label { again }
  b x=0? goto { done }
  drop
  b a b mod local { a b }
  goto { again }
  label { done }
  drop
  a
}

1071 462 gcd  # 21
```
