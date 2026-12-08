// Fixed program executed by fuzz_klee_seed: several symbolic objects of
// different sizes, so a fuzzed .ktest seed can match, truncate or extend them.
#include "klee/klee.h"

int main(void) {
  unsigned char tag[4];
  int n;
  char s[8];
  short w[3];
  klee_make_symbolic(tag, sizeof tag, "tag");
  klee_make_symbolic(&n, sizeof n, "n");
  klee_make_symbolic(s, sizeof s, "s");
  klee_make_symbolic(w, sizeof w, "w");
  int score = 0;
  if (tag[0] == 'K' && tag[1] == 'L') score += 2;
  if (tag[2] > tag[3]) score++;
  if (n > 1000) score += 3;
  else if (n < 0) score--;
  for (int i = 0; i < 8; i++)
    if (s[i] == 'x') score++;
  if (w[0] + w[1] == w[2]) score += 4;
  return score;
}
