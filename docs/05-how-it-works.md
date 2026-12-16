# 5. How the system works

This chapter describes the complete system: what happens from the moment you type `quaO compile app.obq` until a native binary exists, how every checker reaches its decisions, what the generated C++ looks like, how the runtime behaves while your program executes, and which guarantees do and do not hold. To watch all of it live on your own program, use [`quaO see-proces`](09-see-proces.md).

## 5.1 The big picture

```
 app.obq (+ .obh libraries via #use)
      |
      v
 +--------------------------------------------------------------+
 |  CLLM compiler  (quaO, written in C++)                       |
 |                                                              |
 |  [1] check   load -> classify -> block structure -> types    |
 |              -> borrow checker + logic checker               |
 |  [2] construct  statements -> C++ text (#line to .obq)       |
 |  [3] runtime    objq_runtime.hpp written next to the C++     |
 |  [4] verify     g++ -fsyntax-only on the generated C++       |
 |  [5] optimise   rewrite passes to a fixed point, regenerate, |
 |                 verify again                                 |
 |  [6] build      g++ with flags chosen from uname / --isa     |
 +--------------------------------------------------------------+
      |
      v
 native binary (x86_64 or ARM64)  --->  the process that runs your program
```
Design goals, in order: (1) reject unsafe or illogical programs before they exist as binaries, (2) produce binaries as fast as the gcc backend allows, (3) keep full C++ interoperability, (4) make every decision explainable (`see-proces`, `explain`, line-accurate diagnostics).

The compiler is a single C++20 program of about 3.5 thousand lines plus a 450-line runtime header. It needs only g++ and the GNU assembler. The runtime is embedded in the compiler binary (`.incbin`), so `quaO` is self-contained at run time except for the g++ it drives.

## 5.2 Source files of the compiler
| File | Responsibility |
|---|---|
| `src/common.hpp` | `Diags` (diagnostics), the lexer (`lex`), `splitTop`, `stripOuterParens`, the constant-expression evaluator (`evalConst`), the trace sink used by `see-proces` |
| `src/frontend.hpp` | `Stmt`/`K` (statement kinds), `stripComments`, `loadFile` (`#use`), `classify`, `parseProgram` (block structure), `bindTypes` |
| `src/analyze.hpp` | `Analyzer`: borrow checker + logic checker |
| `src/rules.hpp` | the registry of rules (id, text, example, fix) behind `rules`/`explain` |
| `src/codegen.hpp` | `tx` (expression translation), optimiser passes, `Gen` (C++ emitter) |
| `src/driver.hpp` | `build()` (the six stages), gcc flags per architecture, PGO, sanitizer builds, child-process runner, diff |
| `src/shared.hpp` | `shared-compile`: export rules, C-ABI wrappers, header and pkg-config generation, `.so` build, Debian package builder |
| `src/main.cpp` | the 36 commands |
| `runtime/objq_runtime.hpp` | the runtime library (embedded into the compiler) |

## 5.3 Stage 1: checking the source

### 5.3.1 Loading (`loadFile`)
The file is read line by line. Comments are removed with a small state machine that understands string/character literals (so `"//"` inside a string is safe) and recognises `//`, `\\` and `/* ... */` (which may span lines). Empty lines vanish. A line `#use(x.obh)` is replaced, **in place**, by the loaded lines of `x.obh` (path relative to the including file); a stack of canonical paths detects circular use. Every surviving line keeps its original file name and line number, which is what later makes diagnostics and `#line` directives exact.

### 5.3.2 Classification (`classify`)
Each line becomes a `Stmt` with a *kind* (`K::Var`, `K::If`, `K::Print`, `K::Raw`, ...). Recognition is by anchored patterns on the trimmed line: `int main:` is `MainOpen`; `return end` is `MainClose`; `end` is `End`; `var ...` is `Var` (with qualifier const/constexpr); `set(x == T) = true` is `Set`; `func(...)` parses the name, parameter list and `-> type`; `if/elseif/else/while/for/when/is/loop/repeat/range/bench` open blocks or arms; `stop/next/unreachable/check/return` are simple statements; `printf/print/println/write` (optionally `/n`) are `Print`. A line that starts with an OQ keyword but has the wrong shape is an `E-SYNTAX` error with the correct form in the message. Everything else is `K::Raw` (C++ passed through).

`Print` arguments are split by a token scanner: a top-level comma splits; so do two adjacent *operand* tokens (identifier, number, string, closing bracket followed by identifier, number, string) unless one of them is an operator word (`and`, `or`, `bitand`, ...).

### 5.3.3 Block structure (`parseProgram`)
A stack of open blocks is maintained. Every opener (`If While For When Loop Repeat Range Bench FuncOpen`) pushes; `End` pops and records the matching index both ways (`match`); `ElseIf/Else/Is` are checked against the top of the stack (`else` only after `if`, `is` only inside `when`, nothing after `else`). A *context* variable (`top`, `main`, `func`) decides what is legal: control blocks only inside `main`/`func`, `func` only at top level or directly inside `main` (the context stack remembers where to return), mutable globals rejected (M27), code after `return end` rejected, `.obh` files restricted to functions/consts. Unclosed blocks at end of file are reported at the line where the block opened.

### 5.3.4 Binding manual types (`bindTypes`)
For every `var x`, the binder scans forward in the same block (nesting depth tracked, stopping at the end of the block, at an arm boundary, or at a redeclaration of `x`) for the first `set(x == T) = true`. The type text is attached to the `var`. A `var` without a `set` is `E-TYPE`; a `set` bound to nothing is `L14`; two `set`s for one variable is `L15`.

### 5.3.5 Expressions
Expressions are not parsed into a tree. They are tokenised (`lex`) and the checkers pattern-match on tokens. The one real expression parser is the **constant evaluator** (`evalConst`): a precedence-climbing parser over literals, parentheses, unary `- + ! ~` and the binary operators `* / % + - < > <= >= == != & ^ | && ||`. It rejects everything else (identifiers, calls, shifts), tracks integer overflow with `__builtin_*_overflow`, refuses division by zero, and only accepts integer results that fit in `int`. It powers L03 (constant conditions), L01 (zero divisors), L08 (literal ranges), S01 (folding), and the constant `step` of `range`.

### 5.3.6 The borrow checker
The `Analyzer` walks the statement list once, keeping:
- a **pool** of every tracked variable (name, type, const, used, ownership state, allocation kind, buffer length);
- a stack of **scopes** (lists of variable ids), one per block or arm;
- a stack of **frames** (one per open block) holding a *snapshot* of all ownership states at block entry, the end-states of finished arms, the states recorded at each `stop`, and flags (`div` = this path has already left, `exits`, `infinite`).

Ownership states: **None** (not an owner), **Owned**, **Freed**, **Moved**. Allocation kinds: `new`, `new[]`, `malloc/calloc`, `Buf` (RAII, never leaks), and "owner from a function or an `own` parameter".

Transfer rules (each violation is a numbered rule):
- `var p = new T` / `p = new T` / `malloc` / a call to a function declared `-> T*` makes `p` *Owned*. Assigning a new allocation to an owner that is still *Owned* is a leak (M06).
- `delete p` / `delete[] p` / `free(p)` moves *Owned* to *Freed* if the form matches the allocation (M11, M12), complains about *Freed* (M03), *Moved* or *None* (M05).
- `var q = move(p)` / `q = move(p)` / `f(move(p))`: *Owned* becomes *Moved* in `p`, and `q` (or the callee's `own` parameter) becomes *Owned*. Copying an owner (`q = p`) is M14. Using a *Freed* or *Moved* name is M04 / M13.
- At **scope close**, any variable still *Owned* is a leak (M02); unused variables are M18.
- At **`return`/`exit`/`abort`/`stop`/`next`**, every *Owned* variable in the scopes being left is a leak (M07/M08), except the one being returned.
- At **block start** the frame snapshots all states. Each **arm** (`elseif/else/is`) restarts from the snapshot; when the arm ends, its end-state is recorded unless the arm already diverged. At the block's `end`, all recorded states plus the implicit "no else" path must agree, otherwise M09.
- At the end of a **loop**, the body's end-state must equal the entry snapshot (otherwise the second iteration would see something different: M10). `stop` states are merged to compute the state after the loop.
- `own x = alloc(T, n)` is *Buf*: it never leaks, but `move` and literal out-of-bounds indices (M15) are still checked, and `delete`/`free` on it is M26.

What is **not** tracked: pointers stored inside structs/containers, aliases through references, and ownership inside raw C++ declarations (a raw `T* p = new T` is rejected outright by M31 so it cannot hide).

### 5.3.7 The logic checker
The same walk applies token-level checks to each expression and structure checks to each block:
- *Expressions:* constant zero divisors; `==`/`!=` involving floating-point variables or literals (the checker knows each variable's declared type); identical operands; shift counts against type width; unsigned compared with 0; chained comparisons `a < b < c` (template angle brackets such as `static_cast<T>(x)` are recognised and ignored); `!a == b`; `&`/`|` between comparisons; integer literal division in a floating context; literal index out of an `own` buffer.
- *Conditions:* `=` inside a condition; constant conditions via `evalConst`.
- *Loops:* `for` header direction versus condition (`i < n; i--`), `<= x.len()` off-by-one, literal `repeat`/`range` counts, loops with no `stop`/`return`/`exit` (L07).
- *Structure:* empty blocks, duplicate `elseif` conditions, duplicate or missing `when` arms, unreachable code (the frame's `div` flag), `return` inside `main`, array declarations over 1 MiB or with a variable length.
- *Program level:* duplicate functions, call arity (L10), functions never called (L12, only for `.obq`), duplicate declarations, shadowing (M19), writes to `const`.
- *Typing:* a literal initial value is checked against the declared type (strings vs numbers, floating value in an integer type, range of `int`/`i8`/`u32`/...).

Errors stop the pipeline after stage 1. Warnings (S13) are printed and compilation continues.

## 5.4 Stage 2: constructing C++

`Gen` walks the checked statements and emits C++. Before every statement it emits `#line N "file.obq"`, so both stage-4 and stage-6 gcc diagnostics are reported against your `.obq` line numbers.

| OQ | Generated C++ |
|---|---|
| `int main:` ... `return end` | `int main() { ... return 0; }` |
| `var x = e` + `set(x == int)` | `int x = e;` |
| `const var` / `consterpx var` | `const T x = e;` / `constexpr T x = e;` |
| `set(...)` | nothing (it only supplies the type) |
| `own b = alloc(T, n)` | `auto b = oq::alloc<T>(n);` |
| `func(f(i64 a)) -> i64:` | `static inline auto f(i64 a) -> i64 {` (hoisted; `always_inline` when small) |
| `if/elseif/else/end` | `if (..) { } else if (..) { } else { }` |
| `while` | `while (..) {` |
| `for (..):` | `for (..) {` (`var` becomes `auto`) |
| `loop:` | `for (;;) {` |
| `repeat(n):` | `for (::i64 _oq_r1 = 0, _oq_n1 = (n); _oq_r1 < _oq_n1; ++_oq_r1) {` |
| `range(i,a,b,s):` | `for (::i64 i = (a), _oq_e1 = (b); i < _oq_e1; i += (s)) {` (`>` when the step is negative) |
| `when x:` `is a,b:` `else:` | `{ auto&& _oq_w1 = (x); if (_oq_w1 == (a) \|\| _oq_w1 == (b)) { } else { } }` |
| `stop` / `next` | `break;` / `continue;` |
| `check(c, "m")` | `OQ_CHECK((c), "m", "file", line);` |
| `unreachable` | `::oq::fail("unreachable", ...)` |
| `bench:` | `{ ::oq::BenchScope _oq_b1("file:line"); ... }` |
| `printf/n(a b)` | `oq::print_nl(a, b);` |
| `printf/n("v=%d", v)` | `std::printf("v=%d" "\n", v);` |
| `write(a, b)` | `oq::put(a, b);` |
| `var x = input()` | `T x = oq::read<T>();` |
| `[1, 2, 3]` | `oq::arr({1, 2, 3})` |
| `move(x)` | `std::move(x)` |
| `std::endl` | `'\n'` |
| any other line | raw C++, with `;` added when needed |

Details worth knowing:
- **Hoisting.** Functions (including those written inside `main`) are emitted into a declaration section that precedes `main`; `main` is emitted last into its own buffer. A function written inside `main` therefore cannot capture `main`'s locals.
- **Semicolons.** `withSemi` appends `;` to raw lines unless they end in `; { } , ( [ :` or an operator; a balanced single line ending in `}` that is a declaration, initialisation, lambda or struct gets `;` while ordinary braced blocks do not.
- **Expression translation (`tx`).** Tokens are rewritten in place: array literals (distinguished from indexing, lambda captures and attributes by the previous token and the token after the matching `]`), `move`, `input`, `write`, `std::endl`.

## 5.5 Stage 3: the runtime
The runtime header is written next to the generated C++ and included by it. See [the runtime reference](06-runtime-api.md). Internals worth knowing:
- **Output modes.** At start-up the runtime picks one of two modes. In *direct* mode (stdout is a file or pipe and the program uses no other stdout writer) each print call formats straight into a private 64 KiB buffer, written with `write(2)` when full, before input, before a fatal message and at exit. In *stdio* mode (stdout is a terminal, or the program also uses `cout/printf/puts/fwrite/syscall/...`) each print call fills a small stack buffer and does one `fwrite_unlocked` into the normal stdio buffer, so ordering with other writers is exactly the C/C++ ordering. Stage 2 decides by scanning the raw C++ lines and emits `#define OQ_STDIO_SYNC` when another writer is present. Integers are formatted with a two-digit lookup table, floating point with `std::to_chars` (shortest round-trip form).
- **Input.** `read<T>()` uses `getc_unlocked` on stdin and `std::from_chars`, about 8x faster than `cin >>`. It shares the stdio buffer, so `std::cin >>` and `scanf` can be mixed freely (the default `sync_with_stdio(true)` makes `cin` read from the same buffer).
- **Arrays**: `Array<T>` wraps `std::vector<T>` and checks every index; the failure path is a separate `cold`, `noinline` function so the hot path stays small. `Buf<T>` is a `unique_ptr<T[]>` with the same checks.
- **Failure model**: runtime violations (`check`, bounds, `unreachable`, bad `input`) flush pending output, print one `[objective-quartz] ...` line to stderr and call `abort()`. The process dies with SIGABRT (shell status 134).
- **Matrix kernels.** `Matrix::operator*` packs panels of B and runs a register-blocked 4-row micro-kernel: AVX-512 (4x16) or AVX2 (4x8) on x86_64, selected at run time with `__builtin_cpu_supports` (so even a `portable` build uses the best kernel the CPU has), NEON (4x8) on ARM64, and cache-blocked scalar loops elsewhere. SIMD lanes run across columns and every element is accumulated in the same order with separate multiply and add, so all kernels give **bit-identical** results to the naive product (checked bit for bit by `tests/rt/matmul_exact.cpp`).
- **Numerics**: Neumaier summation (`ksum`, branch-free), exact sequential `dot`, fast reassociated `dotf`/`sumf` (fixed lane layout, deterministic and identical on x86_64 and ARM64), and a xoshiro256** generator.

## 5.6 Stage 4: verifying the generated C++
`g++ -std=c++20 -fsyntax-only` with `-Wall -Wextra` is run on the generated file. This catches what the token-level checkers cannot: undeclared names, type errors, wrong call signatures. Messages arrive with `.obq` line numbers. If this fails the build stops here.

## 5.7 Stage 5: optimising
Three rewrite passes operate on the checked statement list:
- **S01 constant folding** of constant `var` initial values (via `evalConst`);
- **S02 print merging** of consecutive literal prints into one `oq::put(...)`;
- **S03 `std::endl` -> `'\n'`** on raw lines.

They run repeatedly until a round changes nothing (at most 500). The C++ is then regenerated and **verified again** with gcc, so a bug in an optimiser pass can never reach the final binary silently. The real machine-level optimisation (inlining, vectorisation, unrolling, LTO) is done by gcc in stage 6. `see-proces` prints every rewrite and a before/after diff.

## 5.8 Stage 6: building the binary
The driver detects the host with `uname(2)` and normalises it to `x86_64` or `arm64`. Flags are assembled from the architecture and `--isa`:
- common: `-std=c++20 -O3 -flto -fno-plt -fomit-frame-pointer -fno-semantic-interposition -fstrict-aliasing -fno-math-errno -ffp-contract=off -ffunction-sections -fdata-sections -Wl,--gc-sections`;
- x86_64: `-march=native -mtune=native` (or `-march=x86-64-v2/v3/v4`);
- arm64: `-mcpu=native` (or `-march=armv8-a` / `-march=armv9-a`);
- plus a set of warnings promoted to errors (uninitialised use, array bounds, use-after-free, mismatched new/delete, format errors, ...).

Cross-compilation requires `--cxx` naming a cross g++. With `--pgo` the driver builds an instrumented binary, runs it once with empty stdin (120 s limit), then rebuilds using the collected profile. `verify` swaps in `-fsanitize=address,undefined` instead. `asm` emits `.s` without LTO.

## 5.9 What happens when the program runs
The binary is an ordinary native Linux process. `main` is the C++ `main` generated from `int main:`; `return end` is `return 0`. All output goes through the stdio buffer, which is flushed at exit and before reading input. `quaO run` and `see-proces --run` start it with `fork` + `execv` and wait with `wait4`, which is how `see-proces` reports pid, exit status or signal, user/system CPU time and peak resident memory. Input and output are inherited, so interactive programs behave exactly as if started from the shell.

## 5.10 Verification model
| Layer | What it proves |
|---|---|
| Stage 1 checkers | ownership/leak/logic violations in the supported patterns are rejected before any code exists |
| Stage 4/5 gcc verification | the generated C++ is valid, before and after optimisation |
| Stage 6 promoted warnings | uninitialised reads, out-of-bounds constants, mismatched new/delete, format mismatches fail the build |
| Runtime checks | array/buffer bounds, `check`, `unreachable`, input failures abort with a located message |
| `quaO verify` | ASan + UBSan + LeakSanitizer actually execute the program |
| `quaO test` | 91 checks: 15 programs must run with exact output, 65 must be rejected with the right rule, 1 must warn, 3 runtime unit tests (bit-exact matrix kernels, reductions, stdio-consistent input), 1 shared library used from C++ and C, 6 export-rule rejections |
| `quaO selftest` | 33 internal checks including a full compile and a `see-proces` run |
| ARM64 | binaries built with a cross compiler and executed under `qemu-aarch64` (v8a, v9a) |

## 5.11 Guarantees and non-guarantees
**Guaranteed:** every pattern listed in the [rule reference](03-rules.md) is rejected deterministically with a line-accurate message; array/buffer accesses are bounds-checked at run time (unless `--unsafe-fast`); results of floating-point code are identical across x86_64 and ARM64 (`-ffp-contract=off`); the optimiser's output is re-verified.

**Not guaranteed:** absence of all bugs or leaks in arbitrary programs (raw C++, pointers inside structs, and logic errors outside the rules are beyond the checkers); speed beyond what gcc delivers for the same C++ (see [performance](07-performance.md)); behaviour on hardware you have not tested (ARM64 was verified under qemu, not on real ARM silicon).

## 5.12 Shared libraries (`shared-compile`)
`quaO shared-compile lib.obh` reuses stages 1-5 on a `.obh` and replaces stage 6:
1. **Check**: the normal borrow/logic checkers run on every function, then the export rules X01-X04 (explicit C-ABI types, no pointer results, no `own` parameters, no `oq_` names).
2. **Generate**: `Gen` runs in *export mode*. Functions go into `namespace oqimpl` (functions starting with `_` stay internal); for every exported function an `extern "C"` wrapper with default visibility is appended. Wrappers convert `const char*` to `std::string`, copy `strings` results with `malloc` (`oq::dup_cstr`), and turn any escaping C++ exception into a located abort. Three helpers per library (`<name>_alloc/_free/_version`), a C header and a pkg-config file are generated from the same function list.
3. **Verify and build**: `g++ -fsyntax-only`, then `g++ -shared -fPIC -fvisibility=hidden -Wl,-soname,lib<name>.so.<major> -Wl,-z,relro -Wl,-z,now -Wl,--as-needed` with the architecture flags (default ISA `portable`).
4. **Link names and metadata**: `lib<name>.so.X.Y.Z`, `lib<name>.so.X`, `lib<name>.so`, `<name>.h`, `<name>.pc`.
5. **Packages** (`--deb`): staging trees for `lib<name><major>` and `lib<name>-dev` are assembled (multiarch paths, stripped non-executable library, `shlibs`, `triggers`, `md5sums`, `copyright`, `changelog.gz`) and built with `dpkg-deb --root-owner-group -Zxz`.
Libraries define `OQ_LIBRARY` and `OQ_STDIO_SYNC`: the runtime does not touch stdout buffering, install `atexit` handlers or use a private output buffer inside a library. There is no garbage collector anywhere; ownership rules at the boundary are listed in [shared libraries](10-shared-libraries.md).

## 5.13 Extending the system
1. Add an entry to `src/rules.hpp` (id, category, text, example, fix).
2. Implement the check in `src/analyze.hpp` with `E("CODE", "message")` (or `D.warn` for a warning).
3. Add `tests/fail/CODE_name.obq` whose first line is `// expect: CODE` (or `tests/warn/`).
4. `./build.sh && ./quaO test tests` must be green; regenerate `docs/03-rules.md`.
