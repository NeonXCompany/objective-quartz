# 4. CLI reference

`quaO` and `qua` are the same program: `quaO <command> [arguments]`. There are **36 commands**. `quaO help` prints this list.

## Build options (compile, run, asm, emit, verify, time, passes, size, stats, see-proces, ...)
| Option | Meaning |
|---|---|
| `-o FILE` | output file (default: source name without extension, next to the source) |
| `--arch x86_64\|arm64` | target architecture (default: host, from `uname`). A target different from the host requires `--cxx` |
| `--isa ...` | arm64: `native` (`-mcpu=native`), `portable`/`v8a` (`-march=armv8-a`), `v9a` (`-march=armv9-a`). x86_64: `native` (`-march=native -mtune=native`), `portable` (`-mtune=generic`, baseline CPU), `v2`, `v3`, `v4` (`-march=x86-64-vN`) |
| `--cxx G++` | C++ compiler to use (e.g. `aarch64-linux-gnu-g++`) |
| `--pgo` | two-stage PGO (optional; measure first, see [performance](07-performance.md)) |
| `--unsafe-fast` | disable array/buffer bounds checks (`-DOQ_NO_BOUNDS`) |
| `--no-lto` | do not pass `-flto` (faster compile) |
| `--static` | link statically |
| `-q` | quiet |
| `--` | (run, see-proces) everything after it is passed to the program |

## Compile and run
| Command | What it does |
|---|---|
| `compile file.obq [options]` | the six CLLM stages -> native binary; prints the binary path |
| `run file.obq [options] [-- args]` | compile, then run; the program's exit code is forwarded |
| `see-proces file.obq [--run] [--brief] [--only N] [options] [-- args]` | **watch the compile (and run) process step by step**, see [see-proces](09-see-proces.md) |
| `shared-compile lib.obh [--name N] [--version X.Y.Z] [--out DIR] [--deb] [--maintainer M] [--description T] [--arch A --cxx G++ --isa I] [--no-lto]` | compile a `.obh` into a **C-ABI shared library** (+ header, pkg-config file; `--deb` also builds Debian packages). See [shared libraries](10-shared-libraries.md) and [Debian packages](11-debian-packages.md) |
| `check file.obq` | stage 1 only (borrow + logic checkers); exit code 1 on errors |
| `emit file.obq` | print the generated C++ (after optimisation) |
| `asm file.obq [--arch ..]` | produce assembly `.s` (without LTO) |
| `make file.Qmake [target]` | build from a `.Qmake` makefile |
| `verify file.obq` | build with ASan+UBSan+LSan, run, report |
| `time file.obq` | time of each compile stage |
| `passes file.obq` | optimizer pass report (iterations, constant folds, print merges, ...) |
| `size file.obq\|binary` | binary size |

## Tests and benchmarks
| Command | What it does |
|---|---|
| `test [dir]` | default `tests/`: every `pass/*.obq` must compile and its output must equal `*.expected` (stdin from `*.in`, exit code from `*.rc`); every `fail/*.obq` must be rejected with the code in its `// expect: CODE` comment; every `warn/*.obq` must compile with the expected warning; every `rt/*.cpp` is a runtime unit test (plain C++ against the runtime header); every `shared/*.obh` is built as a shared library and linked from a C++ and a C harness; every `shared-fail/*.obh` must be rejected by an export rule |
| `bench [dir]` | default `bench/`: for each `x.obq` that has a C++ twin `x.cpp`, compare OQ against `g++ -O2` and `g++ -O3 -march=native` (best of 5) and check that outputs are identical |
| `selftest` | 33 internal checks (constant evaluator, lexer, expression translator, classifier, full pipeline, see-proces) |

## Rules and language
| Command | What it does |
|---|---|
| `rules` / `rules-mem` / `rules-logic` / `rules-speed` | list rules (all / borrow checker / logic checker / speed) |
| `explain ID` | explain one rule, e.g. `explain M02` |
| `keywords` | list the keywords |
| `types` | list the data types |

## Utilities
| Command | What it does |
|---|---|
| `new name` | create `name.obq` with a sample program |
| `init [dir]` | create a project (`project.Qmake`, `src/main.obq`) |
| `clean [dir]` | delete every `.quaO-build` folder under `dir` |
| `stats file.obq` | source statistics (statements, vars, funcs, loops, ...) |
| `deps file.obq` | source files that take part (`#use`) and `#include`s |
| `tokens file.obq` | dump tokens per line |
| `blocks file.obq` | dump the block structure / statement classification |
| `fmt file.obq [--write]` | normalise indentation (2 spaces per level); without `--write` prints to stdout |
| `shell` | interactive shell (`quaO>`): type the same commands, `exit` to leave |

## Information and diagnosis
| Command | What it does |
|---|---|
| `version` | print the version |
| `arch` | host architecture and supported targets |
| `flags [--arch ..] [--isa ..]` | the gcc flags that will be used, and the warnings promoted to errors |
| `doctor` | check g++, version, runtime, LTO, sanitizers, PGO, cross compilers, qemu |
| `help` | help |

## gcc flags used (stage 6)
Common: `-std=c++20 -O3 -fomit-frame-pointer -fno-plt -fno-semantic-interposition -ffp-contract=off -fno-math-errno -fstrict-aliasing -pipe -ffunction-sections -fdata-sections -Wl,--gc-sections -flto` (+ ISA flags). Warnings promoted to errors: `return-type uninitialized maybe-uninitialized array-bounds format narrowing overflow div-by-zero use-after-free dangling-pointer free-nonheap-object mismatched-new-delete stringop-overflow restrict`.

`-ffp-contract=off` disables automatic FMA so floating-point results are identical on x86_64 and ARM64. `-fno-math-errno` only stops math functions from setting `errno`; it does not change result values.

## Files produced
`<source folder>/.quaO-build/<name>/` holds `<name>.cpp` (the generated C++, using `#line` so gcc errors point at the `.obq` source) and `objq_runtime.hpp` (the runtime). `quaO clean` removes it.

<a id="qmake"></a>
## `.Qmake` format
A text file; comments with `#`, `//`, `\\`. Directives:
```
out: build                 # output folder (relative to the .Qmake file), default "."
flags: --isa v8a --pgo     # build options for every target
default: app               # target built when none is named
target app: src/main.obq               # target NAME: file.obq [extra options]
target tool: src/tool.obq --no-lto
```
`qua make project.Qmake` builds the default target (or all targets when `default` is absent); `qua make project.Qmake tool` builds one target. Output goes to `out/NAME`. Exit code 1 if any target fails.

## Environment
`OQ_KERNEL=scalar|avx2|avx512|neon` forces the matrix kernel of a compiled program (used by the tests to prove that all kernels give bit-identical results).

## Exit codes
`0` success, `1` compile/test/verify failure, `2` usage error (arguments/files).
