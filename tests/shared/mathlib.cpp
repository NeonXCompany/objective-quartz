#include <cstdio>
#include "mathlib.h"
int main() {
  std::printf("%s\n", mathlib_version());
  std::printf("%lld\n", (long long)square(12));
  std::printf("%g\n", hypot2(3, 4));
  std::printf("%g\n", scale(1.25));
  char* g = greet("quartz");
  std::printf("%s\n", g);
  mathlib_free(g);
  double v[3] = {1, 2, 3.5};
  std::printf("%g\n", sum_array(v, 3));
  int64_t sq[5];
  fill_squares(sq, 5);
  std::printf("%lld %lld %lld\n", (long long)sq[2], (long long)sq[3], (long long)sq[4]);
  double a[3] = {1, 2, 3}, b[3] = {4, 5, 6};
  std::printf("%g\n", dot3(a, b));
  std::printf("%lld\n", (long long)checked_div(84, 2));
  return 0;
}
