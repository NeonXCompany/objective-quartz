# 6. Runtime reference (`objq_runtime.hpp`)

The runtime is a single C++20 header that the generated code includes automatically. Everything lives in namespace `oq` except the type aliases. Raw C++ lines inside an OQ program may use all of it directly (e.g. `oq::Matrix`).

## Type aliases (global)
`i8 i16 i32 i64` (`int8_t..int64_t`), `u8 u16 u32 u64` (`uint8_t..uint64_t`), `f32` (`float`), `f64` (`double`), `number` (`double`), `strings` (`std::string`).

## Output
| API | Behaviour |
|---|---|
| `oq::print_nl(a, b, ...)` | print the arguments separated by a space, then `\n` |
| `oq::print_(a, b, ...)` | separated by a space, no newline |
| `oq::put(a, b, ...)` | no separator, no newline |
| `OQ_PRINTF(fmt, ...)` | `printf`-style formatting through the same buffer (keeps `-Wformat` checking); used for `printf/n("v=%d", v)` |
| `oq::flush()` | write out everything this program has printed (private buffer and stdio buffer) |

Formatting: `bool` -> `true/false`; `char` -> the character; integers -> two-digit lookup table; floating point -> `std::to_chars` (shortest string that reads back exactly); null `const char*` -> `(null)`; string-like -> its contents; pointers -> `%p`; other types -> `operator<<`.

**Output modes** (chosen once at start-up, see [how it works](05-how-it-works.md#55-stage-3-the-runtime)): *direct* (private 64 KiB buffer written with `write(2)`; used when stdout is a file or pipe and the program uses no other stdout writer) and *stdio* (one `fwrite_unlocked` per call into the stdio buffer; used for terminals and whenever the program also uses `cout/printf/puts/fwrite/syscall/...`). The buffer is flushed when full, before input, before a fatal message and at exit. Terminals always see line-buffered output.

Macros that change this: `OQ_STDIO_SYNC` (force stdio mode; the compiler defines it automatically when needed), `OQ_LOCKED_IO` (use locked `fwrite`: only needed if several threads print at the same time), `OQ_LIBRARY` (shared libraries: never touch stdout buffering).

## Input
| API | Behaviour |
|---|---|
| `oq::read<T>(prompt = "")` | print the prompt, flush pending output, read a `T` straight from stdio with `getc_unlocked` + `std::from_chars`. `std::string`: one line (the rest of a line left by a previous number is discarded first). `char`, `bool`, integers, floating point: one whitespace-separated token. Failure aborts with a message |
| `oq::input()` / `oq::input("prompt")` | an object that converts to the destination type (`int n = oq::input();`) |

Because `read` shares the stdio buffer, `std::cin >>` and `scanf` may be mixed with it freely (as long as `sync_with_stdio(true)`, the default, is kept).

## `oq::Array<T>` (dynamic array, bounds-checked)
| Member | Meaning |
|---|---|
| `Array()`, `Array(n, value)` | empty / `n` elements |
| `len()`, `size()` | length (signed, `int64`) |
| `empty()` | |
| `operator[](i64)` | checked access (abort + message `index N is out of bounds (length M)`); `-DOQ_NO_BOUNDS` / `--unsafe-fast` removes the check |
| `push(x)`, `pop()`, `back()` | append / remove-and-return the last / last element (abort when empty) |
| `clear() reserve(n) resize(n) fill(x)` | |
| `data() begin() end()` | raw pointer and iterators (range-for works) |

Factories: `oq::arr({a, b, c})` (used by the literal `[a, b, c]`; integer elements become `i64`, `const char*` becomes `std::string`, other types stay as they are; mixing int and double in one literal cannot be deduced, write `1.0`), `oq::zeros<T>(n)`, `oq::filled(n, v)`.

## `oq::Buf<T>` and `oq::alloc<T>(n)` (single-owner buffer)
RAII (`unique_ptr<T[]>`), zero-initialised, released automatically, move-only, always bounds-checked. `len()`, `operator[]`, `data()`, `begin()`, `end()`. `alloc` aborts when `n < 0`. This is what `own x = alloc(T, n)` creates.

## Run-time checks
| API | Meaning |
|---|---|
| `OQ_CHECK(cond, "message", "file", line)` | used by `check()`; on failure prints `[objective-quartz] check failed: message (file:line)` and calls `abort()` |
| `oq::fail(kind, file, line, message)` | print a message and `abort()` (cold, noinline) |
| `oq::BenchScope` | RAII timer behind `bench:`; prints to stderr |

## Numerics
| API | Meaning |
|---|---|
| `oq::near(a, b, rel = 1e-9, abs = 1e-12)` | tolerant floating-point comparison |
| `oq::ksum(Array<double>)` | Neumaier summation (tiny accumulated error); `ksum([0.1, 0.2, 0.3])` is exactly `0.6`. Sequential order, identical on every architecture |
| `oq::dot(a, b)` | dot product in exact sequential order (lengths must match) |
| `oq::dotf(a, b)`, `oq::dotf(pa, pb, n)` | **fast** dot product: 16 independent SIMD lanes (GCC vector extensions: AVX/SSE on x86_64, NEON on ARM64). The summation is reassociated, so the last bits differ from `dot`, but the result is deterministic and bit-identical on x86_64 and ARM64. About 2.8x faster than `dot` on cache-resident data |
| `oq::sumf(a)`, `oq::sumf(p, n)` | fast reassociated sum, same properties as `dotf` |
| `oq::Rng(seed)` | xoshiro256**: `next()` (u64), `uniform()` ([0,1) with 53 bits), `range(lo, hi)` ([lo,hi) without modulo bias). Deterministic per seed |
| `oq::Matrix(r, c)` | row-major double matrix, zero-initialised; `(i,j)` bounds-checked; `rows() cols() t() data()`, `Matrix::identity(n)`; `operator*` uses register-blocked SIMD micro-kernels (AVX-512/AVX2 chosen at run time on x86_64, NEON on ARM64, blocked scalar loops elsewhere). Every element is summed in the same order as the naive triple loop with separate multiply and add (no FMA), so the result is **bit-identical** to it and across kernels and architectures |
| `oq::matrix_kernel()` | name of the kernel in use: `avx512`, `avx2`, `neon` or `scalar`. Environment `OQ_KERNEL=<name>` forces one (for testing); `oq::use_matrix_kernel("avx2")` does the same from code |
| `oq::dup_cstr(std::string)` | malloc'd C string copy (used by shared libraries for `strings` results) |
| `oq::now_ns()` | monotonic clock in nanoseconds |

## Macros
`OQ_NO_BOUNDS` (defined by `--unsafe-fast`): turn off bounds checks of `Array` and `Buf`. `OQ_STDIO_SYNC`, `OQ_LOCKED_IO`, `OQ_LIBRARY`: see Output. `OQ_EXPORT`: default-visibility attribute used by generated shared-library wrappers.

## Runtime licence
The runtime is licensed GPL-3.0-or-later like the rest of the project. Because it is compiled into every binary, read the licence note in the [FAQ](08-faq-limitations-license.md#license).
