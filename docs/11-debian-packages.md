# 11. Debian packages

Two kinds of Debian packages are supported:

1. **The Objective-Quartz toolchain itself** (`objective-quartz`): built from the `debian/` directory with `dpkg-buildpackage`.
2. **Your libraries**: `quaO shared-compile lib.obh --deb` produces `libNAMEn` (runtime) and `libNAME-dev` (header, `.so` link, pkg-config file).

Both were built and tested on Debian-family tooling (dpkg 1.22): installed with `dpkg -i`, used, removed again, and checked with `lintian`.

## 1. The toolchain package `objective-quartz`

### What it contains
| Path | Content |
|---|---|
| `/usr/bin/quaO`, `/usr/bin/qua` | the compiler (`qua` is a symlink) |
| `/usr/include/objq/objq_runtime.hpp` | the runtime header (namespace `oq`), usable from plain C++ with `#include <objq/objq_runtime.hpp>` |
| `/usr/share/man/man1/quaO.1.gz`, `qua.1.gz` | manual pages |
| `/usr/share/doc/objective-quartz/` | documentation (`index.md`, chapters 1-11), README, CHANGELOG, `copyright`, `examples/` |
| `/usr/share/icons/hicolor/...` | the logo (SVG and 256x256 PNG) |

Dependencies: `g++ (>= 4:11)` (the compiler drives it), plus the libc/libstdc++ versions of the build machine. Suggested: cross compilers (`g++-aarch64-linux-gnu`), `qemu-user`, `dpkg-dev`.

### Build and install
```
sudo apt install build-essential debhelper dpkg-dev        # build tools
cd objective-quartz-1.1.0                                    # the unpacked source
dpkg-buildpackage -us -uc -b                                 # unsigned binary build
sudo apt install ../objective-quartz_1.1.0_amd64.deb         # or: sudo dpkg -i ...
quaO version
```
`dpkg-buildpackage` compiles the compiler with the distribution's hardening flags (`dpkg-buildflags`), then runs `quaO selftest` and `quaO test tests` as the package test suite (skip with `DEB_BUILD_OPTIONS=nocheck`; tests are skipped automatically when cross-building).

The package is `Architecture: amd64 arm64`. **Build it on the release you target** (ideally in a clean chroot with `sbuild`/`pbuilder`): `Depends` on libc6/libstdc++6 are computed from the build machine, so a package built on a newer release needs a newer libc than an older release provides.

### Cross-building the arm64 package on an amd64 machine
```
sudo apt install g++-aarch64-linux-gnu binutils-aarch64-linux-gnu
dpkg-buildpackage -aarm64 -us -uc -b -d
```
The result is a genuine `arm64` package (the binary is `ELF 64-bit ... ARM aarch64`). When cross-building, `dh_shlibdeps` cannot inspect target libraries, so the `Depends` line in `debian/control` (`libc6 (>= 2.34), libstdc++6 (>= 11)`) is used as written.

### Remove
```
sudo apt remove objective-quartz        # or: sudo dpkg -r objective-quartz
```
The package installs only files under `/usr` and creates no configuration or state, so removal leaves nothing behind.

### Package metadata you will want to change
`debian/control` (`Maintainer`, `Homepage`), `debian/copyright`, and `debian/changelog` (the maintainer line and date). They currently say "The Objective-Quartz authors <noreply@objective-quartz.invalid>" and an `.invalid` homepage because no real address was given. For uploads, sign the package (`debsign`, or build without `-us -uc`).

## 2. Library packages: `shared-compile --deb`

```
quaO shared-compile mathlib.obh --version 1.2.0 --out build --deb \
     --maintainer "Your Name <you@example.org>" --description "Math helpers"
```
Produces, next to the `.so`:
```
build/libmathlib1_1.2.0_amd64.deb         runtime package (name = lib + NAME + SONAME major)
build/libmathlib-dev_1.2.0_amd64.deb      development package
```
| Package | Installs |
|---|---|
| `libmathlib1` | `/usr/lib/<multiarch>/libmathlib.so.1.2.0`, the `libmathlib.so.1` SONAME link, `copyright`, `changelog.gz`; control files `shlibs` (so packages that link against it get the right dependency), `triggers` (`activate-noawait ldconfig`) and `md5sums` |
| `libmathlib-dev` | `/usr/include/mathlib/mathlib.h`, `/usr/lib/<multiarch>/libmathlib.so` link, `/usr/lib/<multiarch>/pkgconfig/mathlib.pc`; depends on `libmathlib1 (= 1.2.0)` |

`<multiarch>` is `x86_64-linux-gnu` or `aarch64-linux-gnu`, chosen from `--arch`. Both packages are `Multi-Arch: same`, owned by `root:root`, compressed with xz (readable by every dpkg since 1.15.6), the library is stripped (with the cross `strip` when cross-compiling) and installed non-executable as Debian policy requires.

Real session (amd64, run in the test environment):
```
$ dpkg -i libmathlib1_1.0.0_amd64.deb libmathlib-dev_1.0.0_amd64.deb
$ pkg-config --cflags --libs mathlib
-I/usr/include/mathlib -lmathlib
$ g++ use.cpp $(pkg-config --cflags --libs mathlib) -o use && ./use
81 1.0.0
$ dpkg -r libmathlib-dev libmathlib1        # nothing is left in /usr/lib
```
`lintian` reports no errors or warnings on these packages.

Licensing note: the Objective-Quartz runtime (GPL-3.0-or-later) is compiled into every library, so the generated `copyright` file states that the library is distributed under GPL-3+. See [FAQ: license](08-faq-limitations-license.md#license).

## Verifying packages
```
lintian objective-quartz_1.1.0_amd64.deb
dpkg-deb -I objective-quartz_1.1.0_amd64.deb      # control data
dpkg-deb -c objective-quartz_1.1.0_amd64.deb      # file list
```
