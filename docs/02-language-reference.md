# 2. Language reference

Objective-Quartz (*OQ*) is a line-oriented compiled language. Each `.obq` file is checked, translated to C++20, and built by gcc into a native binary. Because the target is C++, **all C++ syntax, keywords, headers and libraries remain usable** on raw lines.

## 2.1 File structure

### `.obq` (program)
```
#include<stdio.h>        // required
#include<iostream>       // required
#use(library.obh)        // optional
const var limit = 100    // optional: global constant
set(limit == int) = true
int main:
  ...                    // program body
return end
```
- The two `#include` lines are mandatory (rule `L19`). Extra `#include`s are free (`#include<vector>`, ...).
- Outside `main`/`func` you may write: `#include`, `#use`, `const var`/`constexpr var` + `set`, `func`, and raw C++ lines (e.g. `struct`, `using`, `template`) which must be complete, valid C++ including semicolons.
- Mutable global variables are forbidden (M27).
- `main` ends with `return end` (not `return 0`); the exit code is 0. To exit early use `exit(code)`.

### `.obh` (library header)
May contain only `func`, `const var`/`constexpr var` + `set`, `#include`, `#use` and comments. No `main` or other code (`E-OBH`). Unused functions in a `.obh` are not flagged as bloat (L12 only applies to `.obq` files). `#use` paths are relative to the file containing them, merged in place; circular loading is rejected (`E-USE`). Loading the same `.obh` twice gives `L11` (duplicate func).

### `.Qmake`
Build file; see the [CLI reference](04-cli-reference.md#qmake).

## 2.2 Lexical rules
- One statement per line; semicolons are optional on OQ lines. Blocks are closed with `end`.
- Comments: `// ...`, `\\ ...` (two backslashes) and `/* ... */` (may span lines).
- Identifiers: `[A-Za-z_][A-Za-z0-9_]*`, case-sensitive.
- Literals: integers (decimal, `0x..`, `0b..`, digit separator `'`), floating point (`1.5`, `1e-3`), strings `"..."`, characters `'x'`, `true`/`false`, arrays `[a, b, c]`.

## 2.3 Data types
Every `var` must have its type declared with `set(name == type) = true` (same block, after the `var`).

| OQ type | C++ result | Notes |
|---|---|---|
| `int` | `int` | 32-bit |
| `float` | `float` | 32-bit |
| `number` | `double` | 64-bit, the main floating-point type |
| `strings` | `std::string` | |
| `array` | `oq::Array<T>` (via `auto`) | `T` comes from the `[..]` literal; indexing is bounds-checked |
| `i8 i16 i32 i64` | `int8_t..int64_t` | runtime aliases |
| `u8 u16 u32 u64` | `uint8_t..uint64_t` | runtime aliases |
| `f32 f64` | `float`, `double` | runtime aliases |
| `bool`, `char` | same | |
| any C++ type | same | e.g. `int*`, `std::vector<int>`; the type text may contain identifiers, `::`, `<>`, `,`, `*`, `&` |

Related rules: type must match the literal (L17), the literal must fit the type (L08), a `var` without an initial value is rejected (M17), duplicate `set` (L15), `set` without `var` (L14).

## 2.4 Variables
```
var x = 5
set(x == int) = true          // manual type declaration
const var c = 10              // constant (cannot be changed: L16)
set(c == int) = true
consterpx var k = 4           // constexpr; aliases: constexpr var, consteprx var
set(k == int) = true
own buf = alloc(i64, 16)      // single-owner buffer (see 2.9); the element type is given to alloc
```
Rules: unique name per scope (L13), no hiding a variable of an outer scope (M19), must be used (M18).
Plain C++ declarations are also allowed as raw lines (`unsigned int u = 5`) but those variables are not tracked by the checkers.

## 2.5 Expressions and operators
Expressions are ordinary C++ expressions: `+ - * / % ! ? : < > <= >= == != && || & | ^ ~ << >>`, the alternative tokens `and or not xor bitand bitor compl and_eq or_eq xor_eq not_eq`, calls, indexing, member access (`.`, `->`, `::`), lambdas, templates.

OQ additions:
- The array literal `[1, 2, 3]` becomes `oq::arr({1,2,3})`; nesting `[[1,2],[3,4]]` works. Lambda captures `[&](...)` and attributes `[[nodiscard]]` are left untouched.
- `move(x)` becomes `std::move(x)`.
- `input()` / `input("prompt")` (see 2.8).
- `std::endl` is replaced by `'\n'` (S03).

## 2.6 Control statements

| Form | Meaning |
|---|---|
| `if cond:` / `elseif cond:` / `else:` / `end` | branching (`else if cond:` is accepted too). Parentheses around the condition are optional. |
| `while cond:` ... `end` | conditional loop |
| `for (init; cond; step):` ... `end` | C++-style loop. `var` in the header becomes `auto`. Range-for: `for (auto x : a):` |
| `loop:` ... `end` | infinite loop (must have an exit: L07) |
| `repeat(n):` ... `end` | repeat `n` times; `n` is evaluated once |
| `range(i, start, end[, step]):` ... `end` | `i` (i64) from `start` up to but excluding `end`; `step` must be a non-zero constant, negative counts down (`>`) |
| `when expr:` `is a, b:` ... `else:` ... `end` | value matching with `==`, no fallthrough; `else:` is mandatory (L30); duplicate values are rejected |
| `stop` / `next` | `break` / `continue` of the innermost loop |
| `return [value]` | leave a `func` (in `main` use `return end` / `exit()`) |
| `check(cond[, "message"])` | assert the condition; on failure: message + abort (exit status 134) |
| `unreachable` | mark code that must never run; aborts if reached |
| `bench:` ... `end` | time the block; prints `[bench] file:line: X ms` to stderr |

Constant conditions are rejected (L03) except `while true`. `if a = b` is rejected (L02). Code after `return/stop/next/unreachable` is rejected (L06). Empty blocks are rejected (L21).

## 2.7 Functions
```
func(name):                      // one parameter named like the function itself
func(name(void)):                // no parameters
func(name(i64 a, strings s)):    // typed parameters
func(name(i64 a)) -> i64:        // explicit return type
func(take(own int* p)):          // owning parameter (see 2.9)
  ...
end
```
- The return type is deduced (`auto`) when not written. **Recursive functions must write `-> type`.**
- `strings` parameters are passed as `const std::string&`; `array` or untyped parameters as `auto&&` (S04).
- Functions can be written at top level or directly inside `main`; both are hoisted to top level as `static inline` and **do not see `main`'s locals**. A function inside another function or block is rejected.
- Small functions (1-4 statements, no blocks, not recursive) get `always_inline` (S06).
- Argument counts are checked (L10), duplicate names rejected (L11), functions in an `.obq` file that are never called are rejected (L12).
- `main` may call functions written after it (functions are hoisted before `main`). Between functions, write the callee first so return-type deduction is available.

## 2.8 Output and input
```
printf/n(a b c)      // arguments separated by spaces or commas; printed separated by a space + newline
print/n(...)         // same as printf/n
println(...)         // same as print/n
printf(...)  print(...)   // without newline
write(...)           // no separator and no newline
printf/n("v=%d", v)  // a literal containing % plus other arguments = C format (std::printf)
```
- Argument splitting: a comma, or two consecutive operands with no operator between them. `printf/n(a - b, f(x) y)` has 3 arguments: `a - b`, `f(x)`, `y`. A C-style cast `(i64) x` would split; use `static_cast<i64>(x)`, or `(i64)(x)` on a raw line.
- Floating-point numbers print in the shortest form that reads back exactly (`0.1`, `0.30000000000000004`, `1e+21`); `bool` prints `true/false`.
- Output is one `fwrite` per call into the same stdio buffer as `std::cout` (default `sync_with_stdio`), so ordering with `std::cout`/`printf` stays correct. `syscall(SYS_write, ...)` bypasses the buffer: call `std::fflush(stdout)` first when order matters.
- Input: `var x = input()` then `set(x == type)`: it is read according to the type. For `strings` one line is read; for numbers one token. `input("prompt: ")` prints the prompt first. Failing to read a number aborts with a message. `std::cin` still works.

## 2.9 Memory
Pointers created with `new`, `new[]`, `malloc`, `calloc`, a function returning `T*`, or an `own T*` parameter are tracked by the borrow checker:
```
var p = new int(5)            // Owned
set(p == int*) = true
var q = move(p)               // p -> Moved, q -> Owned
set(q == int*) = true
delete q                      // Freed. Without it: M02
```
Required pairs: `new`/`delete`, `new[]`/`delete[]`, `malloc`/`free`. To give ownership to a function: `consume(move(p))` with a parameter `own T* p`. A function that returns an owner is written `-> T*`.

`own buf = alloc(i64, n)` creates an `oq::Buf<i64>`: zero-initialised, released automatically, not copyable, always bounds-checked; `buf.len()`, `buf[i]`, `buf.data()`.

The complete list of rejected violations: [memory rules](03-rules.md#memory-rules-borrow-checker).

## 2.10 C++ interop
- A line that is not recognised as an OQ keyword is **raw C++**; it is passed to gcc with `;` appended when needed (unless the line ends in `; { } , ( [ :` or an operator). A one-line declaration, initialisation or lambda that ends with `}` also gets `;`.
- **Multi-line** C++ statements: write an explicit `;` on the last line.
- C++ blocks with braces stay C++ (`if (x) { ... }`); do not mix them with `end`.
- Inside `main` and `func`, raw lines get partial checks (see the rules); at top level they pass through untouched.
- Every C++ keyword works: `const volatile unsigned signed void delete std:: template struct class namespace using ...`. A plain call to `write` means the OQ `write()` (not POSIX `::write`); use `syscall(SYS_write, ...)` or `::write(...)`.
- `syscall(...)` is the Linux `syscall()` (include `<sys/syscall.h>` for `SYS_*` constants).

## 2.11 Keyword list

**Core (specification):** `printf/n print/n write var set func if else elseif when while for syscall cin #include<> true false std:: delete void i64 i32 const consterpx bitand bitor xor compl and_eq or_eq xor_eq unsigned signed input volatile #use()`

**Additional (10):** `loop repeat range stop next check bench unreachable own move`

Structure: `int main:` `return end` `end` `is`.
Everything else: every C++ keyword (`quaO keywords` prints a summary).

## 2.12 Non-rule diagnostic codes
| Code | Meaning |
|---|---|
| `E-SYNTAX` | an OQ keyword statement with wrong syntax (e.g. `var` without a name) |
| `E-TYPE` | `var` without `set(name == type) = true` |
| `E-TOP` | invalid statement outside `main`/`func` |
| `E-OBH` | `.obh` content other than `func`/`const`/`#include`/`#use` |
| `E-USE` | `#use` failed (file missing / circular) |

Numbered rules (`M..`, `L..`, `S..`) are in the [rule reference](03-rules.md).

## 2.13 Exit codes
- Compiler: `0` success, `1` compile/test failure, `2` usage error.
- Compiled program: the code from `exit(n)`, `0` for `return end`; runtime violations (`check`, array bounds, `unreachable`) call `abort` -> `SIGABRT` (status 134 in a shell).
