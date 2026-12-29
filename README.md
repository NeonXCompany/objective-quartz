<p align="center"><img src="branding/logo.svg" alt="Objective-Quartz logo" width="160"></p>

# Objective-Quartz

**Objective-Quartz** is a low-level **compiled** programming language (not an interpreter) for exact logic, fast computation, simulation, machine learning, games, hardware and VMs. Its compiler, **CLLM**, checks a program (borrow checker + logic checker), translates it to C++20, and builds a native binary with gcc for **x86_64** and **ARM64 (v8a / v9a)** on Linux. The compiler and the runtime are written in C++.

```
#include<stdio.h>
#include<iostream>
int main:
  var sum = 0
  set(sum == i64) = true
  range(i, 1, 11):
    sum = sum + i
  end
  printf/n("sum 1..10 =" sum)
return end
```
```
$ ./quaO run sum.obq
sum 1..10 = 55
```

## Features
- **Compiled to native binaries**; gcc flags are chosen automatically from the architecture (`uname`): `-O3`, `-march/-mcpu`, LTO and more.
- **Borrow checker** (31 rules): tracks pointer ownership through branches and loops; rejects leaks, double free, use-after-free, use-after-move and more.
- **Logic checker** (33 rules): division by zero, `=` in conditions, `==` on floating point, chained comparisons, unreachable code, loops without an exit, literals out of range, off-by-one and more.
- **Manually declared types** (`var x = ..` + `set(x == type) = true`): `int float number strings array` plus aliases `i8..i64 u8..u64`.
- **Safe memory**: `own x = alloc(T, n)` (RAII, bounds-checked), bounds-checked arrays, `check()`, `unreachable`.
- **Full C++ interop**: every C++ keyword, the STL, templates, lambdas and structs on raw lines.
- **Fast runtime**: buffered printing, 8x faster `input`, SIMD `Matrix` kernels (AVX-512/AVX2/NEON with run-time dispatch, bit-identical to the naive loop), fast `dotf`/`sumf`, `Array`, xoshiro256** `Rng`, Neumaier summation.
- **Shared libraries**: `quaO shared-compile lib.obh` builds a C-ABI `.so` (+ header, pkg-config file) that C and C++ programs call. Manual memory, **no garbage collector**.
- **Debian packages**: the toolchain is packaged (`debian/`), and `shared-compile --deb` builds `lib<name>N` + `lib<name>-dev` packages.
- **Tooling**: 36 commands (`check emit asm make test bench verify doctor fmt shell see-proces shared-compile ...`), `.obh` libraries, `.Qmake` builds.
- **See the whole process**: `quaO see-proces file.obq --run` shows every compile stage and the running process with real data.
- **Identical numeric results across architectures** (`-ffp-contract=off`).

## Quick start
From a Debian-family system, install the package: `sudo apt install ./objective-quartz_1.1.0_amd64.deb` (see [Debian packages](docs/11-debian-packages.md)). From source:
```
tar xzf objective-quartz.tar.gz && cd objq
./build.sh                       # needs g++ >= 11 (Linux)
./quaO doctor                    # check the toolchain
./quaO run examples/funcs.obq
./quaO see-proces examples/vars.obq --run
./quaO test tests                # 91 checks
```
Cross-compile for ARM64: `./quaO compile app.obq --arch arm64 --cxx aarch64-linux-gnu-g++ --isa v8a --static`.

## Documentation
Start at [docs/index.md](docs/index.md):
1. [Getting started](docs/01-getting-started.md)
2. [Language reference](docs/02-language-reference.md) - every keyword, type and syntax form
3. [Rule reference](docs/03-rules.md) - 83 rules with real examples and messages
4. [CLI reference](docs/04-cli-reference.md) - 36 commands, options, `.Qmake`
5. [How the system works](docs/05-how-it-works.md) - the complete system, stage by stage
6. [Runtime reference](docs/06-runtime-api.md)
7. [Performance](docs/07-performance.md) - real benchmarks
8. [FAQ, limitations, license](docs/08-faq-limitations-license.md)
9. [see-proces](docs/09-see-proces.md) - watch compile and run
10. [Shared libraries](docs/10-shared-libraries.md) - `.obh` to C-ABI `.so`
11. [Debian packages](docs/11-debian-packages.md) - install the toolchain and your libraries with dpkg/apt

## Honest status
| Claim | Reality |
|---|---|
| Compiled, not interpreted | Yes |
| x86_64 and ARM64 v8a/v9a | x86_64 tested natively. ARM64 tested with a cross gcc + qemu-user (v8a and v9a); **not yet tested on real ARM hardware** |
| At least 2.5x faster than C++ | **Not met in general.** Pure computation equals g++ -O3 (same backend). Measured gains only in printing (about 2.1x) and `Matrix` (1.65x-2.5x). See [performance](docs/07-performance.md) |
| No memory leaks / no bugs | Guaranteed within the checkers' coverage, plus `quaO verify` (ASan/UBSan/LSan) and run-time bounds checks. Not a proof for arbitrary raw C++ |
| Number of rules | 31 memory + 33 logic + 4 shared-library + 15 speed = 83, each implemented and tested |
| Runtime 2x faster | **Partly.** Input 8x, matrix products 2.4x-3.6x on SIMD CPUs, fast reductions 2.8x. Printing and exact reductions are **not** 2x faster. See [performance](docs/07-performance.md) |
| Testing | 91 automated checks (programs, rejections, runtime unit tests, shared library from C and C++) + 33 internal checks, all passing |

## License
GNU General Public License v3.0 or later (`GPL-3.0-or-later`). See [LICENSE](LICENSE). Read the note about the runtime that is embedded in compiled binaries in the [FAQ](docs/08-faq-limitations-license.md#license).


This project is licensed under the **GNU General Public License v3.0** — see the [LICENSE.txt](LICENSE.txt) file for details.

**Runtime Exception:** Output executables and object code compiled using this toolchain (including injected runtime routines) are governed by the **GCC Runtime Library Exception v3.1** — see [COPYING.RUNTIME](COPYING.RUNTIME). You are free to distribute your compiled programs under any license of your choice, including proprietary or commercial terms.


### Download Self-hosted Version (v1.6.0 or 1.3.1)

Download the archive directly:
* **[objective-quartz-selfhost-1.6.0.tar.gz](https://github.com/NeonXCompany/objective-quartz/releases/download/Selfhosted/objective-quartz-selfhost-1.6.0.tar.gz)**

  
[![Download 1.3.1 version](https://img.shields.io/badge/Download-Self--hosted%20v1.3.1-blue?style=for-the-badge&logo=github)](https://github.com/NeonXCompany/objective-quartz/releases/download/Selfhosted/objective-quartz-selfhost-1.3.1.tar.gz)


[![Download direct binary]
## Downloads

Ready binaries are available on the [releases page](https://github.com/NeonXCompany/objective-quartz/releases/tag/binary):

| Architecture | Download |
| --- | --- |
| x64 | [quaO-X64-VERSION](https://github.com/NeonXCompany/objective-quartz/releases/download/binary/quaO-X64-VERSION) |
| ARM64 | [quaO-ARM64-VERSION](https://github.com/NeonXCompany/objective-quartz/releases/download/binary/quaO-ARM64-VERSION) |

### Quick start
1 download the binary
2 rename the binary to quaO
and finish
only for linux


Copyright (C) 2026 The Objective-Quartz authors.
