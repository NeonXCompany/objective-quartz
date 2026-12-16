#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
  std::vector<uint8_t> comp(20000001, 0);
  int64_t cnt = 0;
  for (int64_t i = 2; i * i <= 20000000; i++)
    if (comp[i] == 0)
      for (int64_t j = i * i; j <= 20000000; j += i) comp[j] = 1;
  for (int64_t i = 2; i <= 20000000; i++)
    if (comp[i] == 0) cnt = cnt + 1;
  std::printf("primes %lld\n", (long long)cnt);
}
