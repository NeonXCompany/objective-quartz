#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
int main() {
  double x = 0.0, v = 1.0, dt = 0.0001;
  for (int64_t i = 0; i < 200000000; i++) {
    v = v - x * dt;
    x = x + v * dt;
  }
  char b[64];
  auto r = std::to_chars(b, b + 64, x);
  *r.ptr = 0;
  std::printf("x %s\n", b);
}
