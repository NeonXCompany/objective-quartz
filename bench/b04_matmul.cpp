#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
  const int n = 500;
  std::vector<double> a(n * n), b(n * n), c(n * n, 0.0);
  for (int i = 0; i < n; i++)
    for (int j = 0; j < n; j++) {
      a[i * n + j] = (double)((i * 3 + j) % 11) / 4.0;
      b[i * n + j] = (double)((i + j * 5) % 13) / 4.0;
    }
  for (int i = 0; i < n; i++)
    for (int j = 0; j < n; j++) {
      double s = 0.0;
      for (int k = 0; k < n; k++) s += a[i * n + k] * b[k * n + j];
      c[i * n + j] = s;
    }
  int64_t cs = 0;
  for (int i = 0; i < n * n; i++) cs = cs + (int64_t)(c[i] * 16.0);
  std::printf("checksum %lld\n", (long long)cs);
}
