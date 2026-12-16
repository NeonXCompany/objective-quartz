// Every matrix kernel must give results bit-identical to the naive triple loop (k ascending, no FMA).
#include <cstdio>
#include <cstring>
#include <vector>
#include "objq_runtime.hpp"
static bool run_case(int M, int K, int N, oq::Rng& rng) {
  oq::Matrix a(M, K), b(K, N);
  for (int i = 0; i < M; i++)
    for (int k = 0; k < K; k++) a(i, k) = (rng.uniform() - 0.5) * (rng.range(0, 3) == 0 ? 1e6 : 10.0);
  for (int k = 0; k < K; k++)
    for (int j = 0; j < N; j++) b(k, j) = (rng.uniform() - 0.5) * (rng.range(0, 3) == 0 ? 1e-3 : 100.0);
  oq::Matrix c = a * b;
  for (int i = 0; i < M; i++)
    for (int j = 0; j < N; j++) {
      double s = 0.0;
      for (int k = 0; k < K; k++) s += a(i, k) * b(k, j);
      double got = c(i, j);
      if (std::memcmp(&s, &got, sizeof s) != 0) return false;
    }
  return true;
}
int main() {
  const char* kernels[] = {"scalar", "avx2", "avx512", "neon"};
  const int sizes[][3] = {{1, 1, 1}, {3, 5, 7}, {4, 8, 16}, {5, 9, 17}, {17, 33, 65}, {64, 64, 64}, {100, 37, 129}, {8, 300, 8}, {257, 255, 259}, {2, 700, 3}};
  int used = 0;
  for (const char* k : kernels) {
    if (!oq::use_matrix_kernel(k)) continue;
    ++used;
    oq::Rng rng(12345);
    for (auto& s : sizes)
      if (!run_case(s[0], s[1], s[2], rng)) {
        std::printf("MISMATCH kernel=%s size=%dx%dx%d\n", k, s[0], s[1], s[2]);
        return 1;
      }
  }
  if (used < 1) return 2;
  std::printf("matmul bit-exact OK\n");
  return 0;
}
