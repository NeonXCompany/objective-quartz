# 10. Shared libraries: `shared-compile`

`quaO shared-compile lib.obh` turns a function library written in Objective-Quartz into a normal **C-ABI shared library** (`.so`) that C, C++ (and any language with a C FFI: Python `ctypes`, Rust, Go, ...) can call. It also writes the C header and a `pkg-config` file, and with `--deb` it builds installable Debian packages (see [Debian packages](11-debian-packages.md)).

## Memory model: manual, no garbage collector
Objective-Quartz has **no garbage collector** and no hidden allocation. Memory is managed manually and checked statically (borrow checker, [rules M01-M31](03-rules.md)). A shared library keeps exactly that model, with a few simple conventions at the boundary so nobody has to guess who frees what:

| What crosses the boundary | Who owns it | Rule |
|---|---|---|
| scalar arguments / results | nobody (copied) | - |
| `const char*` argument (`strings` parameter) | the **caller** | borrowed for the duration of the call; the library never keeps or frees it |
| `char*` result (`strings` return) | the **caller** | NUL-terminated, allocated with `malloc`; release with `<name>_free(p)` (or plain `free(p)`) |
| pointer argument (`T*`, `const T*`) | the **caller** | a borrowed buffer; pass its length as a separate argument |
| returning a raw pointer | forbidden (X02) | return a string, or fill a caller-supplied buffer |
| `own` pointer parameters | forbidden (X03) | ownership would be ambiguous across the boundary |

Every library also exports three helpers: `<name>_alloc(size_t)`, `<name>_free(void*)` (thin `malloc`/`free`) and `<name>_version()`.

A broken contract (array bounds, `check()`, `unreachable`, bad input) prints one `[objective-quartz] ...` line to stderr and aborts the process; a C++ exception can never escape into a C caller (it is caught and reported the same way).

## Quick start
`mathlib.obh` (only functions, constants and includes are allowed in a `.obh`):
```
#include<cmath>
func(_twice(number x)) -> number:       // a leading underscore = internal, not exported
  return x * 2.0
end

func(square(i64 x)) -> i64:
  return x * x
end

func(hypot2(number a, number b)) -> number:
  return std::sqrt(a * a + b * b)
end

func(greet(strings who)) -> strings:
  return "hello, " + who
end

func(sum_array(const number* p, i64 n)) -> number:
  var s = 0.0
  set(s == number) = true
  for (i64 i = 0; i < n; i++):
    s = s + p[i]
  end
  return s
end
```
```
quaO shared-compile mathlib.obh --version 1.0.0 --out build
```
Output (real):
```
[shared 1/6] check functions + export rules (X01-X04)         ok
[shared 2/6] generate C++ (namespace oqimpl + extern "C")       ok
[shared 3/6] verify C++ (syntax/variables/types)              ok
[shared 4/6] gcc -shared (x86_64, isa=portable)               ok
[shared 5/6] soname symlinks, header, pkg-config file          ok
library  build/libmathlib.so.1.0.0
header   build/mathlib.h
pkg-config build/mathlib.pc
exports  square, hypot2, greet, sum_array
```
Files in `build/`: `libmathlib.so.1.0.0` (the library), `libmathlib.so.1` (SONAME link), `libmathlib.so` (link used by `-lmathlib`), `mathlib.h`, `mathlib.pc`.

### Using it from C++
```cpp
#include <cstdio>
#include "mathlib.h"
int main() {
  std::printf("%lld\n", (long long)square(12));        // 144
  char* g = greet("quartz");                           // owned by us now
  std::printf("%s\n", g);                              // hello, quartz
  mathlib_free(g);                                     // manual memory: we release it
  double v[3] = {1, 2, 3.5};
  std::printf("%g\n", sum_array(v, 3));                // 6.5
}
```
```
g++ main.cpp -Ibuild -Lbuild -lmathlib -Wl,-rpath,$PWD/build -o main
```
### Using it from C
```c
#include <stdio.h>
#include <stdlib.h>
#include "mathlib.h"
int main(void) {
  char* s = greet("from C");
  printf("%s\n", s);
  free(s);                 /* same malloc: free() works as well as mathlib_free() */
}
```
### Using it from Python (`ctypes`)
```python
import ctypes
lib = ctypes.CDLL('./build/libmathlib.so.1.0.0')
lib.square.argtypes = [ctypes.c_int64]; lib.square.restype = ctypes.c_int64
lib.greet.argtypes = [ctypes.c_char_p]; lib.greet.restype = ctypes.c_void_p
lib.mathlib_free.argtypes = [ctypes.c_void_p]
p = lib.greet(b"python"); print(lib.square(11), ctypes.string_at(p).decode()); lib.mathlib_free(p)
# 121 hello, python
```
All three examples above were run against the library built from `tests/shared/mathlib.obh` (the C and C++ ones are part of `quaO test`).

## Type mapping
| OQ type in the `.obh` | C type in the header |
|---|---|
| `bool` `char` | `bool` `char` |
| `i8 i16 i32 i64` | `int8_t int16_t int32_t int64_t` |
| `u8 u16 u32 u64` | `uint8_t uint16_t uint32_t uint64_t` |
| `int` `unsigned` `long` `size_t` | the same C types |
| `float` / `f32` | `float` |
| `number` / `double` / `f64` | `double` |
| `strings` (parameter) | `const char*` |
| `strings` (return) | `char*` (malloc'd, caller frees) |
| `T*` / `const T*` with `T` any scalar above or `void` (parameter only) | `T*` / `const T*` |
| `void` (return only) | `void` |

## Export rules
Every top-level `func` is exported except those whose name starts with `_`. Exported functions are checked by the usual borrow/logic checkers **and** four export rules:

| Rule | Meaning |
|---|---|
| X01 | explicit C-ABI types everywhere: typed parameters, `-> type` (use `-> void` for no result), only the types in the table above |
| X02 | no raw-pointer return |
| X03 | no `own` parameter |
| X04 | names starting with `oq_` are reserved |

Examples and exact messages: [rule reference](03-rules.md#shared-library-rules-shared-compile).

## Options
```
quaO shared-compile lib.obh [--name N] [--version X.Y.Z] [--out DIR] [--deb]
        [--maintainer "Name <mail>"] [--description TEXT]
        [--arch x86_64|arm64 --cxx G++] [--isa portable|native|v8a|v9a|v2|v3|v4] [--no-lto] [-q]
```
- `--name` (default: file name, lowercase, `_` becomes `-`) is the library name: `lib<name>.so`, `<name>.h`, `<name>.pc`. It must match `[a-z][a-z0-9+.-]*`. In C identifiers `-` becomes `_` (`my-lib` gives `my_lib_free`).
- `--version X.Y.Z`: the major number is the SONAME (`libNAME.so.X`). Bump the major version when you change an exported signature.
- `--isa` defaults to **portable** so the library runs on any CPU of the architecture (x86_64 baseline, `armv8-a`). The runtime still picks the best matrix kernel at run time (AVX-512/AVX2 on x86_64, NEON on ARM64), so portable does not mean slow.
- Cross-compile: `--arch arm64 --cxx aarch64-linux-gnu-g++`.

## What the compiler generates
Your functions are compiled into `namespace oqimpl`; for each exported function an `extern "C"` wrapper with default visibility is emitted (`-fvisibility=hidden` hides everything else, so `nm -D` shows only your API and the three helpers). The library is linked with `-Wl,-z,relro -Wl,-z,now -Wl,--as-needed` and a proper SONAME.

Libraries never take over stdout: they define `OQ_LIBRARY` and `OQ_STDIO_SYNC`, so the runtime installs no private buffer, no `setvbuf` and no `atexit` handler, and `printf/n` inside a library goes through the host program's normal stdio buffer.

## Limits
- C ABI only: no structs, classes, callbacks or arrays-as-values (use pointer + length).
- Top-level state in a `.obh` is limited to constants, so exported functions are re-entrant by construction (they hold no global state).
- Ownership never crosses the boundary except through the documented `char*` result.
