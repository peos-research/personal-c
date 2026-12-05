#include "test.h"
#include <stddef.h>
struct S {
  int : 3;
  struct Inner{
        int :3;
  } i;
  _Static_assert(sizeof(struct Inner) == 1);
};

_Static_assert(offsetof(struct S, i) == 1);

static_assert(sizeof (char[]){1,2,3} == 3);

int main(void) {
  /* removed for pecc: static_assert as an expression or in for (slimcc only) */
  printf("OK\n");
  return 0;
}
