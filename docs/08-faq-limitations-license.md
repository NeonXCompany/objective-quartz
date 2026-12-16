# 8. FAQ, limitations and license

## Why is it not faster than C++?
Because the final result *is* C++ built by gcc. No language that shares that backend can beat it on pure computation. What can honestly be promised: speed equal to g++ -O3, plus a better runtime than naive C++ idioms, plus statically checked safety. Data: [performance](07-performance.md).

## Is there a garbage collector? How is memory managed?
There is **no garbage collector and no hidden allocation**. Memory is managed manually (`new/delete`, `malloc/free`, `own x = alloc(...)`) and checked statically by the borrow checker; leaks, double frees and use-after-free are rejected at compile time (see [memory rules](03-rules.md#memory-rules-borrow-checker)). The same model applies to shared libraries: ownership never crosses the C boundary except through a documented `malloc`'d string result that the caller frees ([shared libraries](10-shared-libraries.md)).

## Can C++ code use my Objective-Quartz functions?
Yes: put them in a `.obh` and run `quaO shared-compile lib.obh`. You get a C-ABI `.so`, a header and a pkg-config file (usable from C, C++, Python `ctypes`, Rust, Go, ...); `--deb` also builds installable Debian packages ([guide](10-shared-libraries.md)). Plain C++ can also use the runtime header directly: `#include <objq/objq_runtime.hpp>` (installed by the Debian package).

## Are "no bugs / no memory leaks" guaranteed?
Guaranteed **within the checkers' coverage** (see the [memory rules](03-rules.md#memory-rules-borrow-checker)): leaks, double free, use-after-free, use-after-move, overwriting an owner, `new/delete` mismatches and the like, across all branches and loops. Outside that coverage: pointers inside structs/containers, aliases through references, and logic errors that only show at run time. `quaO verify` (ASan/UBSan/LeakSanitizer) and the run-time bounds checks cover part of that gap. No compiler can prove arbitrary programs bug-free.

## Why does `var` need a `set(...)`?
It is part of the language design: types are declared manually so no implicit type can silently change. `set` is written in the same block, after the `var`. Without it: `E-TYPE`.

## Why does `main` end with `return end`?
That is the language syntax. The normal exit code is 0; use `exit(n)` for another code.

## Why does `print/n(a b c)` work without commas?
Two consecutive operands with no operator between them are split into two arguments. Operators (`+ - * ...`) and operator words (`and or not bitand ...`) do not split. A C-style cast `(T) x` would split; use `static_cast<T>(x)`.

## Can I use C++ libraries (STL, Eigen, ...)?
Yes. Add `#include<...>` and use the API on raw lines. Linking non-header-only libraries needs linker flags; the driver currently accepts no custom linker flags (a v1.0 limitation): use header-only libraries or libstdc++/libm/libc.

## Are there multiple files / modules?
One compilation unit per program. `#use(x.obh)` merges function libraries into that unit. There is no per-module incremental compilation.

## How do I see what the compiler is doing?
`quaO see-proces file.obq [--run]` ([guide](09-see-proces.md)). It prints every stage with real data: statement classification, ownership state changes, the C++ generated per statement, every optimiser rewrite, the gcc command, and the running process.

## Known limitations (v1.0)
- Expression checks are token-based; complete type checking is done by gcc (stages 4 and 6), so some type errors surface as gcc errors (still carrying `.obq` line numbers).
- Multi-line raw C++ statements must end their last line with an explicit `;`.
- Array literals that mix int and double must be written consistently (`[1.0, 2.5]`).
- `write(...)` always means the OQ `write()`; for POSIX `write(2)` use `::write(...)`.
- `syscall(SYS_write, ...)` bypasses the stdio buffer: call `std::fflush(stdout)` first when order matters.
- Recursive or mutually calling functions with deduced return types need `-> type`.
- A function written inside `main` does not see `main`'s locals.
- Speed warning S13 only covers `std::list/function/shared_ptr/make_shared` on raw lines.
- Cross-compilation needs a cross `g++` (`--cxx`); `--static` is recommended so binaries run under `qemu-user`.
- ARM64 speed (including the NEON matrix kernel) has not been measured on real hardware; correctness was verified under qemu (v8a and v9a), including the bit-exact kernel test.
- Printing and exact (sequential) reductions were not made 2x faster; see [performance](07-performance.md) for what was and was not.
- Debian packages depend on the libc/libstdc++ versions of the machine that built them; build on the release you target. Maintainer and homepage fields are placeholders (`.invalid`) until you set real ones.
- Shared libraries export a C ABI only (scalars, strings, scalar pointers); no structs, callbacks or ownership transfer.
- LeakSanitizer cannot run where `ptrace` is restricted (`verify` reports it).
- Some comments inside the compiler's source files are still in Indonesian; user-facing messages, documentation and the CLI are in English.

## How do I report a bug or add a rule?
See `CONTRIBUTING.md`. Every fix must come with a test in `tests/`.

<a id="license"></a>
## License
The whole project (compiler, runtime, documentation, tests) is licensed under the **GNU General Public License, version 3 or (at your option) any later version** (`GPL-3.0-or-later`). The full text is in the `LICENSE` file. Each source file carries an `SPDX-License-Identifier: GPL-3.0-or-later` line and a copyright notice.

Things to know:
- **The runtime is embedded in every compiled binary and every shared library** (the same header, under the same GPL license). Distributing such a binary means distributing a work that contains GPL code, so the GPL terms (including offering the corresponding source) apply. If the copyright holder wants compiled programs to be usable under other licenses (as GCC does with its Runtime Library Exception), a *runtime linking exception* must be added to the runtime's license; that has **not** been done and is the copyright holder's decision. This is not legal advice.
- Using the compiler only for your own programs that you do not distribute imposes no obligations.
- The copyright holder is currently written as "The Objective-Quartz authors". Replace it with your name in `LICENSE`-adjacent headers (`src/*`, `runtime/*`, `build.sh`) and `README.md` if appropriate.
