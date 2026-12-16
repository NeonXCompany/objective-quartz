// Runtime micro-benchmarks. Build once against an old runtime and once against the current one, then compare.
// usage: rtbench <section> < input    sections: print input matmul ksum dot dotf
#include <chrono>
#include <cstdio>
#include <cstring>
#include "objq_runtime.hpp"
static double ms(std::chrono::steady_clock::time_point a) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
}
int main(int argc, char** argv) {
  const char* sec = argc > 1 ? argv[1] : "";
  auto t0 = std::chrono::steady_clock::now();
  if (!std::strcmp(sec, "print")) {
    for (int i = 0; i < 3000000; i++) oq::print_nl(i, i * 2);
    std::fflush(stdout);
  } else if (!std::strcmp(sec, "input")) {
    long long s = 0;
    for (int i = 0; i < 2000000; i++) s += oq::read<long long>();
    std::fprintf(stderr, "sum=%lld\n", s);
  } else if (!std::strcmp(sec, "matmul")) {
    const int n = 500;
    oq::Matrix a(n, n), b(n, n);
    for (int i = 0; i < n; i++)
      for (int j = 0; j < n; j++) { a(i, j) = (double)((i * 3 + j) % 11) / 4.0; b(i, j) = (double)((i + j * 5) % 13) / 4.0; }
    double cs = 0;
    for (int r = 0; r < 4; r++) { a(0, 0) += 1.0; auto c = a * b; cs += c(n - 1, n - 1); }
    std::fprintf(stderr, "cs=%g\n", cs);
  } else if (!std::strcmp(sec, "ksum")) {
    oq::Array<double> v(20000000);
    for (int i = 0; i < 20000000; i++) v[i] = (i % 7) * 0.1;
    t0 = std::chrono::steady_clock::now();
    double s = 0;
    for (int r = 0; r < 5; r++) { v[r] += 1.0; s += oq::ksum(v); }
    std::fprintf(stderr, "s=%.17g\n", s);
  } else if (!std::strcmp(sec, "dot_small")) {
    oq::Array<double> v(100000), w(100000);
    for (int i = 0; i < 100000; i++) { v[i] = (i % 7) * 0.1; w[i] = (i % 5) * 0.3; }
    t0 = std::chrono::steady_clock::now();
    double s = 0;
    for (int r = 0; r < 3000; r++) { v[r] += 1.0; s += oq::dot(v, w); }
    std::fprintf(stderr, "s=%.17g\n", s);
  } else if (!std::strcmp(sec, "dot")) {
    oq::Array<double> v(20000000), w(20000000);
    for (int i = 0; i < 20000000; i++) { v[i] = (i % 7) * 0.1; w[i] = (i % 5) * 0.3; }
    t0 = std::chrono::steady_clock::now();
    double s = 0;
    for (int r = 0; r < 5; r++) { v[r] += 1.0; s += oq::dot(v, w); }
    std::fprintf(stderr, "s=%.17g\n", s);
  }
#ifndef V1
  else if (!std::strcmp(sec, "dotf")) {
    oq::Array<double> v(20000000), w(20000000);
    for (int i = 0; i < 20000000; i++) { v[i] = (i % 7) * 0.1; w[i] = (i % 5) * 0.3; }
    t0 = std::chrono::steady_clock::now();
    double s = 0;
    for (int r = 0; r < 5; r++) { v[r] += 1.0; s += oq::dotf(v, w); }
    std::fprintf(stderr, "s=%.17g\n", s);
  } else if (!std::strcmp(sec, "dotf_small")) {  // data fits in L2: compute-bound, where SIMD lanes matter
    oq::Array<double> v(100000), w(100000);
    for (int i = 0; i < 100000; i++) { v[i] = (i % 7) * 0.1; w[i] = (i % 5) * 0.3; }
    t0 = std::chrono::steady_clock::now();
    double s = 0;
    for (int r = 0; r < 3000; r++) { v[r] += 1.0; s += oq::dotf(v, w); }
    std::fprintf(stderr, "s=%.17g\n", s);
  }
#endif
  std::fprintf(stderr, "TIME %s %.1f\n", sec, ms(t0));
}
