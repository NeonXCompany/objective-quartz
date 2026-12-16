# Changelog

Format follows [Keep a Changelog](https://keepachangelog.com/); versions follow [SemVer](https://semver.org/).

## [1.1.0] - 2026-12-13
### Added
- `shared-compile`: turns a `.obh` function library into a C-ABI shared library with SONAME versioning, a C header (`<name>.h`) and a pkg-config file. Manual memory, no garbage collector; export rules X01-X04; used from C++, C and Python `ctypes` in the tests.
- `shared-compile --deb`: builds `lib<name><major>` and `lib<name>-dev` Debian packages (multiarch paths, `shlibs`, `triggers`, `md5sums`, `copyright`, `changelog.gz`); lintian-clean.
- Debian packaging of the toolchain (`debian/`, man pages `quaO(1)`/`qua(1)`, `/usr/include/objq/objq_runtime.hpp`, docs, examples, icons); amd64 package built natively and arm64 package cross-built.
- `--isa portable` (architecture baseline; default for shared libraries).
- New logo and branding files (`branding/`).
- Runtime: SIMD matrix micro-kernels (AVX-512, AVX2 with run-time dispatch; NEON on ARM64; scalar fallback) with results bit-identical to the naive product; `oq::matrix_kernel()` and `OQ_KERNEL`; `oq::dotf`/`oq::sumf` fast deterministic reductions; stdio-based `read<T>` (8x faster than `cin >>`, still consistent with `cin`/`scanf`); optional private output buffer; `oq::flush()`; `OQ_PRINTF`.
- Runtime unit tests (`tests/rt`), shared-library tests (`tests/shared`, `tests/shared-fail`); 91 checks in total.
### Changed
- `quaO version` reports 1.1.0; `quaO help` lists 36 commands.
- Printing and exact reductions were investigated and are **not** faster (formatting-bound / latency-bound); the documentation says so.
### Fixed
- Raw C++ lines ending in `}` (initialisers, lambdas, structs) now get their semicolon.

## [1.0.0] - 2026-12-12
### Added
- CLLM compiler (6 stages) `.obq` -> C++20 -> gcc; Linux x86_64 and ARM64 (v8a, v9a) targets.
- Language: `var/set`, `own/alloc`, `func` (at top level or inside `main`), `if/elseif/else`, `when/is`, `while`, `for`, `loop`, `repeat`, `range`, `stop`, `next`, `check`, `unreachable`, `bench`, `move`, `printf/n print/n println write input syscall cin`, full C++ interop, `#use` + `.obh`, `.Qmake`.
- Borrow checker (31 rules), logic checker (33 rules), speed rules (15).
- 35 CLI commands including `check emit asm make test bench verify doctor shell see-proces`.
- `see-proces`: step-by-step view of the compile and run process (statement classification, ownership trace, per-statement C++, optimiser rewrites, gcc command, child-process report).
- Runtime `objq_runtime.hpp`: fast print/input, `Array`, `Buf`, `Matrix`, `Rng`, `ksum`, `near`.
- 81 automated tests (15 pass, 65 fail, 1 warn) + 33 internal checks; ARM64 verified through qemu.
- GPL-3.0-or-later license and complete English documentation.
- Compiler messages, CLI text and runtime messages are in English.
### Known
- The 2.5x-faster-than-C++ goal is not met for pure computation (see docs/07-performance.md).
