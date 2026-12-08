// libFuzzer harness for KLEE's .ktest reader/writer (lib/Basic/KTest.cpp).
// The public API takes a path, so each input is written to a private temp file,
// read with kTest_fromFile, written back with kTest_toFile and re-read; the
// re-read must yield the same objects (a writer/reader disagreement aborts).
#include "klee/ADT/KTest.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

static std::string g_in, g_out;

static std::string makeTemp(const char *tag) {
  const char *dir = getenv("TMPDIR");
  if (!dir || !*dir) dir = "/tmp";
  std::string t = std::string(dir) + "/klee-ktest-" + tag + "-XXXXXX";
  int fd = mkstemp(&t[0]);
  if (fd < 0) abort();
  close(fd);
  return t;
}

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
  g_in = makeTemp("in");
  g_out = makeTemp("out");
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  FILE *f = fopen(g_in.c_str(), "wb");
  if (!f) abort();
  if (size && fwrite(data, 1, size, f) != size) abort();
  fclose(f);

  (void)kTest_isKTestFile(g_in.c_str());
  KTest *k = kTest_fromFile(g_in.c_str());
  if (!k) return 0;
  unsigned total = kTest_numBytes(k);
  if (kTest_toFile(k, g_out.c_str())) {
    KTest *k2 = kTest_fromFile(g_out.c_str());
    if (!k2) abort();  // we wrote it ourselves: must be readable
    if (k2->numObjects != k->numObjects || kTest_numBytes(k2) != total ||
        k2->numArgs != k->numArgs)
      abort();
    for (unsigned i = 0; i < k->numObjects; i++) {
      if (k->objects[i].numBytes != k2->objects[i].numBytes ||
          memcmp(k->objects[i].bytes, k2->objects[i].bytes,
                 k->objects[i].numBytes) != 0 ||
          strcmp(k->objects[i].name, k2->objects[i].name) != 0)
        abort();
    }
    kTest_free(k2);
  }
  kTest_free(k);
  return 0;
}
