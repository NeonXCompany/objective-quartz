# 7. Performance

## Principle
Objective-Quartz translates to C++ and uses the gcc optimiser. Consequences:
- Pure computation (arithmetic, loops, recursion, unchecked array access) runs **on par with g++ -O3**; OQ cannot beat its own backend on such workloads.
- Real gains come from (a) a runtime that is better than naive C++ idioms (printing, `Matrix`), (b) build flags already chosen per architecture (LTO, native `-march/-mcpu`, `-fno-plt`, gc-sections), and (c) preventing expensive mistakes (leaks, out-of-bounds access).
- **The target "at least 2.5x faster than C++" cannot be promised in general and is not met on the compute benchmarks below.**

## Measured results (end to end)
Machine: x86_64 sandbox (AVX2 + AVX-512), 1 core, g++ 13.3. Time = best of 5 runs (ms); every output was checked to be identical. Command: `./quaO bench bench`. Re-running on the same machine varies by roughly 5 percent.

| program | g++ -O2 | g++ -O3 native | Objective-Quartz | vs -O2 | vs -O3 native |
|---|---|---|---|---|---|
| b01_fib (recursion) | 140.9 | 141.0 | 140.7 | 1.00x | 1.00x |
| b02_collatz (integer) | 610.7 | 596.2 | 618.8 | 0.99x | 0.96x |
| b03_sieve (20 million, `Buf`) | 84.9 | 84.3 | 101.3 | 0.84x | 0.83x |
| b04_matmul (500x500) | 54.1 | 36.3 | 11.7 | 4.63x | 3.11x |
| b05_print (2 million lines) | 222.6 | 216.7 | 87.0 | 2.56x | 2.49x |
| b06_osc (200 million steps, double) | 640.5 | 636.5 | 634.0 | 1.01x | 1.00x |

How to read it:
- `fib/collatz/osc`: identical to C++; no advantage is claimed.
- `sieve`: slightly slower because `Buf` is always bounds-checked (the price of safety). `--unsafe-fast` removes the check.
- `matmul`: the C++ baseline is the naive three-loop product; OQ uses the SIMD micro-kernels of `oq::Matrix::operator*`. A C++ programmer who writes a register-blocked SIMD kernel gets similar speed; the advantage is that the runtime provides it, with bit-identical results.
- `print`: the baseline is `std::cout << ... << '\n'` with default settings (synchronised with stdio). OQ formats into a buffer and writes in large chunks.

## Runtime v1.1 versus v1.0 (component benchmarks)
`bench/rt/rtbench.cpp` is built twice with identical flags (`-O3 -march=native -ffp-contract=off -flto`), once against the v1.0 runtime header and once against the current one. Best of 5, same machine:

| component | v1.0 | v1.1 | speedup | notes |
|---|---|---|---|---|
| read 2 million integers from stdin | 468.4 ms | 57.5 ms | **8.1x** | `getc_unlocked` + `from_chars` instead of `cin >>` |
| `Matrix` 500x500 product x4, AVX-512 kernel | 98.8 ms | 27.4 ms | **3.6x** | register-blocked micro-kernel |
| same, AVX2 kernel (`OQ_KERNEL=avx2`) | 98.8 ms | 40.6 ms | **2.4x** | for CPUs without AVX-512 |
| same, scalar fallback (`OQ_KERNEL=scalar`) | 98.8 ms | 100.9 ms | 1.0x | kept equal to v1.0 for CPUs without SIMD kernels |
| fast dot, 100k elements in L2 (`dotf` vs `dot`) | 167.9 ms (`dot`) | 59.8 ms (`dotf`) | **2.8x** | new function with reassociated (but deterministic) summation |
| print 3 million lines to a pipe | 80 ms | 75 ms | 1.07x | formatting-bound, **not** 2x |
| print 3 million lines to /dev/null | 83 ms | 83 ms | 1.0x | formatting-bound, **not** 2x |
| `ksum`, `dot` (exact, 20 million elements) | 395 / 136 ms | 409 / 136 ms | 1.0x | exact sequential order is latency/memory-bound; unchanged on purpose |

Summary, stated plainly: the runtime is **2x or more faster** for input (8x), matrix products on CPUs with SIMD kernels (2.4x to 3.6x) and the new fast reductions (2.8x on cache-resident data). Printing and the exact (sequential) reductions are **not** 2x faster: printing is bound by number formatting (about 13 ns per integer) and the exact sums by floating-point latency or memory bandwidth, and making them faster would change results or require a different algorithm. Every kernel gives results bit-identical to the naive loop (`tests/rt/matmul_exact.cpp`), on x86_64 and ARM64 alike.

ARM64: the NEON kernel is verified for correctness (bit-exact test passes under qemu); its speed has **not** been measured on real ARM hardware.

## PGO (`--pgo`)
Optional. On these benchmarks PGO was neutral or slower (fib about 0.7x, collatz about 0.5x, sieve/matmul neutral), so it is not on by default. Profiles change branch/cmov decisions; measure on your workload before using it.

## Tips
1. Use `--isa native` (default) for binaries that run on the build machine; `portable` (or `v8a/v9a/v2/v3`) for binaries you distribute. SIMD matrix kernels are chosen at run time, so a `portable` binary still uses AVX-512/AVX2/NEON where the CPU has them.
2. Remove bounds checks only after `quaO verify` is clean: `--unsafe-fast`.
3. `-ffp-contract=off` keeps numerical results identical across CPUs; use `std::fma` explicitly where you want fused operations. Use `oq::dotf`/`oq::sumf` when you do not need the exact sequential rounding.
4. Printing many lines? One `printf/n(a b c)` is far cheaper than a chain of `std::cout << ... << std::endl`.
5. Prefer `own x = alloc(T, n)` / `Array` over `new[]` when you do not need raw pointers.
6. Measure: `quaO time` (compile time), `bench:` (block time), `quaO bench` (against C++), `quaO see-proces --run` (wall/CPU time and peak memory of one run).

## Writing your own benchmark
Put `name.obq` and `name.cpp` (a C++ baseline that prints identical output) in one folder and run `quaO bench folder`. It builds both, runs each 5 times, keeps the fastest and flags `DIFFERENT` when the outputs differ.
