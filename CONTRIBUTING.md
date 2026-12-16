# Contributing

Thank you for wanting to help. The project is licensed GPL-3.0-or-later; by sending a contribution you agree that it is licensed the same way.

## Setting up
```
./build.sh
./quaO selftest
./quaO test tests
```
Everything must be green before and after your change.

## General rules
- The compiler and the runtime are written in C++20 (no dependencies beyond g++/binutils).
- Every behaviour change needs a test: a program that must run in `tests/pass/` (with `.expected`, optionally `.in` and `.rc`), a program that must be rejected in `tests/fail/CODE_name.obq` with `// expect: CODE` on the first line, a case in `tests/warn/`, a runtime unit test in `tests/rt/*.cpp` (plain C++, optional `.in` and `.expected`), or, for shared libraries, `tests/shared/NAME.obh` with `NAME.cpp`/`NAME_c.c` harnesses and `NAME.expected`, or `tests/shared-fail/CODE_name.obh`.

Packaging changes: build with `dpkg-buildpackage -us -uc -b` and run `lintian` on the result; it must stay free of errors and warnings.
- No decorative rules: every entry in `src/rules.hpp` must have a real check and a rejection test.
- Do not add claims to the documentation that a test or benchmark cannot back up.
- Update `docs/` and `CHANGELOG.md`.

## Adding a rule
See "Extending the system" in `docs/05-how-it-works.md`.

## Style
- Format like the existing files (2-space indentation, roughly Google style).
- Diagnostics are written in English and say what is wrong and how to fix it.
- Every new source file starts with the SPDX license header.
- Write new comments in English (some existing comments are still Indonesian).

## Reporting bugs
Include: the smallest `.obq` that triggers it, the output of `quaO emit` and of `quaO see-proces` for that file, `g++ --version`, and the result of `quaO doctor`.
