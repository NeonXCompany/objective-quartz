#include <cstdio>
#include <iostream>
#include <string>
#include "objq_runtime.hpp"
int main() {
  int a = oq::read<int>();
  long long b = oq::read<long long>();
  double c = oq::read<double>();
  std::string line = oq::read<std::string>();   // rest of the line after 3.5 is discarded, then the next line is read
  char ch = oq::read<char>();
  bool f = oq::read<bool>();
  int viaCin = 0; std::cin >> viaCin;           // must continue exactly where oq::read stopped
  int viaScanf = 0; if (std::scanf("%d", &viaScanf) != 1) return 1;
  unsigned u = oq::read<unsigned>();
  oq::print_nl(a, b, c);
  oq::print_nl(line, ch, f);
  oq::print_nl(viaCin, viaScanf, u);
  return 0;
}
