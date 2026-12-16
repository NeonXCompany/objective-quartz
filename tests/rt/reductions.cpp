#include <cmath>
#include <cstdio>
#include <cstring>
#include "objq_runtime.hpp"
static double ksum_ref(const oq::Array<double>& a) {  // textbook Neumaier with branches
  double s = 0.0, c = 0.0;
  for (double x : a) {
    double t = s + x;
    if (std::fabs(s) >= std::fabs(x)) c += (s - t) + x;
    else c += (x - t) + s;
    s = t;
  }
  return s + c;
}
int main() {
  oq::Rng rng(7);
  for (int n : {0, 1, 2, 15, 16, 17, 31, 1000, 4097}) {
    oq::Array<double> a, b;
    for (int i = 0; i < n; i++) { a.push((rng.uniform() - 0.5) * 1e8); b.push(rng.uniform() * 3.0 - 1.0); }
    double x = oq::ksum(a), y = ksum_ref(a);
    if (std::memcmp(&x, &y, sizeof x)) { std::printf("ksum differs from the textbook version at n=%d\n", n); return 1; }
    double d1 = oq::dotf(a, b), d2 = oq::dotf(a, b), ex = n ? oq::dot(a, b) : 0.0;
    if (std::memcmp(&d1, &d2, sizeof d1)) { std::printf("dotf not deterministic\n"); return 1; }
    double scale = 0; for (int i = 0; i < n; i++) scale += std::fabs(a[i] * b[i]);
    if (std::fabs(d1 - ex) > 1e-12 * (scale + 1.0)) { std::printf("dotf too far from dot at n=%d\n", n); return 1; }
  }
  oq::Array<double> t = oq::arr({0.1, 0.2, 0.3});
  if (oq::ksum(t) != 0.6) { std::printf("ksum(0.1,0.2,0.3) != 0.6\n"); return 1; }
  oq::Array<double> ones(100003, 1.0);
  if (oq::sumf(ones) != 100003.0) { std::printf("sumf wrong\n"); return 1; }
  if (!oq::near(1.0, 1.0 + 1e-12) || oq::near(1.0, 1.1)) { std::printf("near wrong\n"); return 1; }
  std::printf("reductions OK\n");
  return 0;
}
