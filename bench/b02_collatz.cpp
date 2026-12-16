#include <cstdint>
#include <cstdio>
int main() {
  int64_t best = 0, bestn = 0;
  for (int64_t n = 1; n < 3000000; n++) {
    int64_t x = n, steps = 0;
    while (x != 1) {
      if (x % 2 == 0) x = x / 2; else x = 3 * x + 1;
      steps = steps + 1;
    }
    if (steps > best) { best = steps; bestn = n; }
  }
  std::printf("best %lld %lld\n", (long long)bestn, (long long)best);
}
