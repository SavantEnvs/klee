// Linked (by mayhem/build.sh) only into /mayhem/klee_replay_create_files, a relink of
// CMake's own klee-replay objects. `klee-replay --create-files-only` creates a fresh
// /tmp/klee-replay-XXXXXX directory per run (tools/klee-replay/file-creator.c,
// replay_create_files: mkdtemp on a hardcoded /tmp template) and, by design, never
// removes it. Under fuzzing that leaves one directory per input, so this removes the
// directory the run created when the process exits (exit/return from main) or when a
// sanitizer reports (death callback); the exit status and the crash are unchanged.
// It only reads the public `replay_dir` global (tools/klee-replay/klee-replay.h).
#define _XOPEN_SOURCE 700
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Weak, so a build without sanitizers (empty SANITIZER_FLAGS) still links.
extern void __sanitizer_set_death_callback(void (*)(void)) __attribute__((weak));

extern char replay_dir[];

static const char kTemplate[] = "/tmp/klee-replay-XXXXXX";

static int remove_cb(const char *path, const struct stat *sb, int type, struct FTW *ftw) {
  (void)sb; (void)type; (void)ftw;
  remove(path);
  return 0;
}

static void cleanup(void) {
  // Untouched template: replay_create_files never ran (or mkdtemp failed).
  if (strncmp(replay_dir, "/tmp/klee-replay-", 17) != 0 || strcmp(replay_dir, kTemplate) == 0)
    return;
  nftw(replay_dir, remove_cb, 16, FTW_DEPTH | FTW_PHYS);
}

__attribute__((constructor)) static void register_cleanup(void) {
  atexit(cleanup);
  if (__sanitizer_set_death_callback) __sanitizer_set_death_callback(cleanup);
}
