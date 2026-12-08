// File-input driver for libkleeRuntest (runtime/Runtest/intrinsics.c): the
// library a program is linked against to replay a .ktest natively. It plays
// the role of such a program: KTEST_FILE names the input .ktest, and the
// klee_* calls below fetch their bytes from it by position, matching names
// and sizes the way a klee-generated test would. intrinsics.c keeps the parsed
// test in static state, so this is one input per process (not libFuzzer).
// KLEE_RUN_TEST_ERRORS_NON_FATAL makes name/size mismatches continue instead
// of exit(1), so mismatched inputs still exercise the rest of the replay.
#include "klee/klee.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: %s <file.ktest>\n", argv[0]);
    return 2;
  }
  setenv("KTEST_FILE", argv[1], 1);
  setenv("KLEE_RUN_TEST_ERRORS_NON_FATAL", "1", 1);

  int n_args;
  char arg0[5], arg1[5];
  unsigned char x[4], data[8];
  klee_make_symbolic(&n_args, sizeof n_args, "n_args");
  klee_make_symbolic(arg0, sizeof arg0, "arg00");
  klee_make_symbolic(arg1, sizeof arg1, "arg01");
  klee_make_symbolic(x, sizeof x, "x");
  klee_make_symbolic(data, sizeof data, "A-data");
  int r = klee_range(0, 16, "r");
  uintptr_t c = klee_choose(4);
  klee_assume(r < 8);
  printf("n_args=%d arg0=%.5s arg1=%.5s x=%02x%02x%02x%02x r=%d c=%lu\n", n_args,
         arg0, arg1, x[0], x[1], x[2], x[3], r, (unsigned long)c);
  return 0;
}
