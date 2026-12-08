// File-input target for KLEE's seeded symbolic execution, the path
// `klee --seed-file=<input.ktest> --only-seed --allow-seed-extension
//  --allow-seed-truncation klee_seed_prog.bc` takes (tools/klee/main.cpp):
// the input is a .ktest read with kTest_fromFile and handed to
// Interpreter::useSeeds, then the fixed program klee_seed_prog.bc (built by
// mayhem/build.sh next to this binary) runs under the Executor, which patches
// each klee_make_symbolic object from the seed (lib/Core/Executor.cpp
// executeMakeSymbolic / seeding; SeedInfo.cpp).
//
// KLEE's Executor can be set up only once per process (klee::Context::initialize
// asserts on a second setModule), so this is a file-input target: one input
// per process (`klee_seed <file.ktest>`). The engine's command-line options are
// fixed at start-up. Executions are bounded by --max-instructions
// and --max-forks (counts, not wall-clock time).
#include "klee/ADT/KTest.h"
#include "klee/Config/config.h"
#include "klee/Core/Interpreter.h"
#include "klee/Support/ModuleUtil.h"

#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/raw_ostream.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

using namespace klee;

namespace {
class NullHandler : public InterpreterHandler {
public:
  llvm::raw_ostream &getInfoStream() const override { return llvm::nulls(); }
  std::string getOutputFilename(const std::string &) override { return "/dev/null"; }
  std::unique_ptr<llvm::raw_fd_ostream> openOutputFile(const std::string &) override {
    std::error_code ec;
    auto f = std::make_unique<llvm::raw_fd_ostream>("/dev/null", ec, llvm::sys::fs::OF_None);
    if (ec) return nullptr;
    return f;
  }
  void incPathsCompleted() override {}
  void incPathsExplored(std::uint32_t) override {}
  void processTestCase(const ExecutionState &, const char *, const char *) override {}
};

std::string g_dir;
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: %s <seed.ktest>\n", argv[0]);
    return 2;
  }
  // As tools/klee/main.cpp does before creating the interpreter.
  llvm::InitializeNativeTarget();
  llvm::InitializeNativeTargetAsmPrinter();
  llvm::InitializeNativeTargetAsmParser();
  char exe[4096];
  ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  if (n <= 0) abort();
  exe[n] = 0;
  g_dir = exe;
  g_dir = g_dir.substr(0, g_dir.rfind('/'));

  const char *args[] = {"klee", "--only-seed", "--allow-seed-extension",
                        "--allow-seed-truncation", "--max-instructions=20000",
                        "--max-forks=16", "--max-memory=500",
                        // Reserve 1 GiB per kdalloc region instead of 10/10/1024/128 GiB:
                        // the fixed program needs a few bytes, and the huge reservations
                        // are paid again by every process.
                        "--kdalloc-globals-size=1", "--kdalloc-constants-size=1",
                        "--kdalloc-heap-size=1", "--kdalloc-stack-size=1",
                        "--use-forked-solver=false", "--output-stats=false",
                        "--output-istats=false"};
  llvm::cl::ParseCommandLineOptions(sizeof args / sizeof args[0], args);

  KTest *seed = kTest_fromFile(argv[1]);
  if (!seed) return 0;

  {
    llvm::LLVMContext ctx;
    std::vector<std::unique_ptr<llvm::Module>> modules;
    std::string err;
    std::string prog = g_dir + "/klee_seed_prog.bc";
    if (!klee::loadFile(prog, ctx, modules, err)) abort();
    std::string libDir = g_dir + "/klee-runtime";
    Interpreter::ModuleOptions opts(libDir, "main", "64_" RUNTIME_CONFIGURATION, /*Optimize=*/false,
                                    /*CheckDivZero=*/true, /*CheckOvershift=*/true);
    NullHandler handler;
    Interpreter::InterpreterOptions iopts;
    std::unique_ptr<Interpreter> interp(Interpreter::create(ctx, iopts, &handler));
    llvm::Module *m = interp->setModule(modules, opts);
    llvm::Function *entry = m->getFunction("main");
    if (!entry) abort();
    std::vector<KTest *> seeds{seed};
    interp->useSeeds(&seeds);
    char arg0[] = "klee_seed_prog";
    char *pargv[] = {arg0, nullptr};
    char *envp[] = {nullptr};
    interp->runFunctionAsMain(entry, 1, pargv, envp);
    interp->useSeeds(nullptr);
  }
  kTest_free(seed);
  return 0;
}
