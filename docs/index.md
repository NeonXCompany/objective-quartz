# Objective-Quartz documentation

| # | Document | Contents |
|---|---|---|
| 1 | [Getting started](01-getting-started.md) | installation, first program, language tour, cross-compiling, troubleshooting |
| 2 | [Language reference](02-language-reference.md) | file structure, types, variables, expressions, control flow, functions, I/O, memory, C++ interop, every keyword |
| 3 | [Rule reference](03-rules.md) | 31 memory + 33 logic + 4 shared-library + 15 speed rules, each with a rejected example and the real compiler message |
| 4 | [CLI reference](04-cli-reference.md) | all 36 commands, build options, the `.Qmake` format, gcc flags, exit codes |
| 5 | [How the system works](05-how-it-works.md) | the complete system: CLLM pipeline, checkers, code generation, optimiser, driver, runtime, process model, guarantees |
| 6 | [Runtime reference](06-runtime-api.md) | the `oq::` API (print, input, Array, Buf, Matrix, Rng, ...) |
| 7 | [Performance](07-performance.md) | measured benchmarks, method, tips |
| 8 | [FAQ, limitations, license](08-faq-limitations-license.md) | known limitations, GPL notes |
| 9 | [see-proces](09-see-proces.md) | watch the compile and run process step by step |
| 10 | [Shared libraries](10-shared-libraries.md) | `shared-compile`: .obh -> C-ABI .so for C/C++/Python, manual memory model, no garbage collector |
| 11 | [Debian packages](11-debian-packages.md) | building and installing `objective-quartz` and your own `lib*` packages |
