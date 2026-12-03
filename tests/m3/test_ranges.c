#include "mm.h"
#include "mm64.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
  assert(OVERLAP(10, 20, 15, 25));
  assert(OVERLAP(15, 25, 10, 20));
  assert(OVERLAP(10, 20, 10, 20));
  assert(!OVERLAP(10, 20, 20, 30));
  assert(!OVERLAP(10, 20, 25, 30));
  assert(!OVERLAP(10, 20, 15, 15));
  assert(!OVERLAP(15, 15, 10, 20));
  assert(!OVERLAP(10, 20, 18, 12));
  assert(!OVERLAP(18, 12, 10, 20));

  assert(INCLUDE(10, 20, 12, 18));
  assert(INCLUDE(10, 20, 10, 20));
  assert(!INCLUDE(12, 18, 10, 20));
  assert(!INCLUDE(10, 20, 18, 25));
  assert(!INCLUDE(10, 20, 5, 12));
  assert(INCLUDE(10, 20, 20, 20));
  assert(!INCLUDE(10, 20, 21, 21));
  assert(!INCLUDE(10, 20, 18, 12));
  assert(!INCLUDE(20, 10, 15, 15));

  addr_t max_addr = (addr_t)-1;
  assert(OVERLAP(max_addr - 2, max_addr, max_addr - 1, max_addr));
  assert(INCLUDE(max_addr - 2, max_addr, max_addr - 1, max_addr));

  addr_t start = 10;
  int overlaps = OVERLAP(start++, 20, 15, 25);
  assert(overlaps && start == 11);

  puts("OVERLAP and INCLUDE: passed isolated range tests");
  return 0;
}
