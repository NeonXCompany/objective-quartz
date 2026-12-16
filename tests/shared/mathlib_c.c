#include <stdio.h>
#include <stdlib.h>
#include "mathlib.h"
int main(void) {
  printf("C: %lld %g\n", (long long)square(7), hypot2(5, 12));
  char* s = greet("from C");
  printf("C: %s\n", s);
  free(s); /* same malloc: free() works as well as mathlib_free() */
  return 0;
}
