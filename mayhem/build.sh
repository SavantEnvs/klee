#!/usr/bin/env bash
#
# mayhem/build.sh — build KLEE's fuzz harnesses and the kleaver oracle.
# Runs in the commit image as `mayhem` in /mayhem. Build trees live under build/ (upstream's
# .gitignore already ignores /build), so `git clean -ffdX` removes them.
#   build/fuzz : KLEE libraries with ASan+UBSan + SanCov, linked into the libFuzzer harnesses
#   build/test : a normal (unsanitized) kleaver for mayhem/test.sh
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
LLVM_DIR="$(llvm-config --cmakedir)"

KLEE_OPTS=(
  -G Ninja
  -DLLVM_DIR="$LLVM_DIR"
  -DENABLE_SOLVER_Z3=ON -DENABLE_SOLVER_STP=OFF -DENABLE_SOLVER_METASMT=OFF
  -DENABLE_POSIX_RUNTIME=OFF -DENABLE_KLEE_UCLIBC=OFF -DENABLE_KLEE_LIBCXX=OFF
  -DENABLE_UNIT_TESTS=OFF -DENABLE_SYSTEM_TESTS=OFF -DENABLE_DOCS=OFF
  -DENABLE_TCMALLOC=OFF
)

# 1) Sanitized + coverage-instrumented KLEE libraries (the fuzzed code).
FUZZ_FLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS -O1 -fsanitize=fuzzer-no-link"
HFLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS -O1"
# LeakSanitizer off for every sanitized binary, including the CMake-built klee-replay.
mkdir -p build/fuzz
$CXX $HFLAGS -c "$SRC/mayhem/lsan_off.cc" -o build/fuzz/lsan_off.o
cmake -S . -B build/fuzz "${KLEE_OPTS[@]}" \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_FLAGS="$FUZZ_FLAGS" -DCMAKE_CXX_FLAGS="$FUZZ_FLAGS" \
  -DCMAKE_C_FLAGS_RELWITHDEBINFO="" -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="" \
  -DCMAKE_EXE_LINKER_FLAGS="$SRC/build/fuzz/lsan_off.o"
cmake --build build/fuzz -j"$MAYHEM_JOBS" --target kleaverSolver kleaverExpr kleeSupport kleeBasic klee-replay klee-exec-tree \
  kleeCore kleeModule BuildKLEERuntimes
cp build/fuzz/bin/klee-replay build/fuzz/bin/klee-exec-tree "$SRC/"

# 2) Harnesses: libFuzzer binary + standalone reproducer each.
LIBDIR=build/fuzz/lib
KLEE_LIBS=(-Wl,--start-group "$LIBDIR"/libkleaverSolver.a "$LIBDIR"/libkleaverExpr.a
           "$LIBDIR"/libkleeSupport.a "$LIBDIR"/libkleeBasic.a -Wl,--end-group)
LLVM_CXXFLAGS="$(llvm-config --cxxflags | sed 's/-fno-exceptions//')"
LLVM_LIBS="$(llvm-config --ldflags) $(llvm-config --link-shared --libs core support) $(llvm-config --system-libs)"
INC=(-I"$SRC/include" -I"$SRC/build/fuzz/include")

$CC $HFLAGS -c "$STANDALONE_FUZZ_MAIN" -o build/fuzz/standalone_main.o

for h in fuzz_ktest fuzz_kquery_parse fuzz_kquery_eval; do
  $CXX $HFLAGS -fsanitize=fuzzer-no-link $LLVM_CXXFLAGS "${INC[@]}" \
    -c "$SRC/mayhem/harnesses/$h.cpp" -o "build/fuzz/$h.o"
  $CXX $HFLAGS $LIB_FUZZING_ENGINE "build/fuzz/$h.o" build/fuzz/lsan_off.o \
    "${KLEE_LIBS[@]}" $LLVM_LIBS -lz3 -lz -o "$SRC/$h"
  $CXX $HFLAGS build/fuzz/standalone_main.o "build/fuzz/$h.o" build/fuzz/lsan_off.o \
    "${KLEE_LIBS[@]}" $LLVM_LIBS -lz3 -lz -o "$SRC/$h-standalone"
done

# KLEE engine driven by a fuzzed seed .ktest: the fixed program + the runtime bitcode
# libraries KLEE links into it (build/fuzz/runtime/lib) sit next to the harness binary.
rm -rf "$SRC/klee-runtime" && cp -r build/fuzz/runtime/lib "$SRC/klee-runtime"
clang -emit-llvm -c -g -O0 -Xclang -disable-O0-optnone -I"$SRC/include" \
  "$SRC/mayhem/harnesses/klee_seed_prog.c" -o "$SRC/klee_seed_prog.bc"
CORE_LIBS=(-Wl,--start-group "$LIBDIR"/libkleeCore.a "$LIBDIR"/libkleeModule.a
           "$LIBDIR"/libkleaverSolver.a "$LIBDIR"/libkleaverExpr.a
           "$LIBDIR"/libkleeSupport.a "$LIBDIR"/libkleeBasic.a -Wl,--end-group)
# Executor is single-use per process, so this is a file-input target (one input per run):
# SanCov stays on the KLEE code.
$CXX $HFLAGS -fsanitize=fuzzer-no-link $LLVM_CXXFLAGS "${INC[@]}" \
  -c "$SRC/mayhem/harnesses/klee_seed.cpp" -o build/fuzz/klee_seed.o
$CXX $HFLAGS -fsanitize=fuzzer-no-link build/fuzz/klee_seed.o build/fuzz/lsan_off.o \
  "${CORE_LIBS[@]}" $LLVM_LIBS -lz3 -lz -lsqlite3 -o "$SRC/klee_seed"

# klee-replay --create-files-only target: CMake's own klee-replay objects relinked with
# klee_replay_cleanup.c, which removes the /tmp/klee-replay-XXXXXX directory each run creates
# (upstream never removes it), so files don't pile up across inputs.
$CC $HFLAGS -fsanitize=fuzzer-no-link -c "$SRC/mayhem/harnesses/klee_replay_cleanup.c" -o build/fuzz/klee_replay_cleanup.o
$CXX $HFLAGS -fsanitize=fuzzer-no-link build/fuzz/tools/klee-replay/CMakeFiles/klee-replay.dir/*.c.o \
  build/fuzz/klee_replay_cleanup.o build/fuzz/lsan_off.o "$LIBDIR"/libkleeBasic.a -lutil $LLVM_LIBS \
  -o "$SRC/klee_replay_create_files"

# libkleeRuntest replay driver: intrinsics.c + KTest.cpp (what libkleeRuntest.so is built
# from, runtime/Runtest/CMakeLists.txt), sanitized and linked statically into a file-input driver.
$CC $HFLAGS -fsanitize=fuzzer-no-link -I"$SRC/include" -c "$SRC/runtime/Runtest/intrinsics.c" -o build/fuzz/intrinsics.o
$CXX $HFLAGS -fsanitize=fuzzer-no-link -I"$SRC/include" -c "$SRC/lib/Basic/KTest.cpp" -o build/fuzz/runtest_KTest.o
$CC $HFLAGS -fsanitize=fuzzer-no-link -I"$SRC/include" -c "$SRC/mayhem/harnesses/runtest_replay.c" -o build/fuzz/runtest_replay.o
$CXX $HFLAGS -fsanitize=fuzzer-no-link build/fuzz/runtest_replay.o build/fuzz/intrinsics.o \
  build/fuzz/runtest_KTest.o build/fuzz/lsan_off.o -o "$SRC/runtest_replay"

# 3) Oracle build: kleaver with the project's normal flags (no sanitizers).
cmake -S . -B build/test "${KLEE_OPTS[@]}" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS"
cmake --build build/test -j"$MAYHEM_JOBS" --target kleaver
