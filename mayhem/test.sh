#!/usr/bin/env bash
#
# mayhem/test.sh — run KLEE's own kleaver lit tests (every test/**/*.kquery with RUN: lines)
# against the normally-built kleaver from mayhem/build.sh (build/test/bin/kleaver).
# A small lit-style runner: each RUN: line is executed in bash with lit's substitutions
# (%kleaver %s %S %p %t); a test passes iff all its RUN lines succeed. The tests check
# kleaver's output (grep/diff/FileCheck on golden text), so a no-op kleaver fails them.
# Tests marked `REQUIRES: stp` are skipped (KLEE is built with Z3 only); `XFAIL: *` tests
# must fail.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
cd "$SRC"

emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

KLEAVER="$SRC/build/test/bin/kleaver"
[ -x "$KLEAVER" ] || { echo "missing $KLEAVER — run mayhem/build.sh" >&2; exit 1; }
FILECHECK="$(command -v FileCheck || command -v FileCheck-19 || echo /usr/lib/llvm-19/bin/FileCheck)"
[ -x "$FILECHECK" ] || { echo "FileCheck not found" >&2; exit 1; }

TMPROOT="$(mktemp -d "${TMPDIR:-/tmp}/klee-lit.XXXXXX")"
trap 'rm -rf "$TMPROOT"' EXIT

passed=0 failed=0 skipped=0
while IFS= read -r f; do
  grep -q 'RUN:' "$f" || continue
  if grep -qE 'REQUIRES:.*stp' "$f"; then skipped=$((skipped+1)); echo "SKIP $f"; continue; fi
  xfail=0; grep -qE 'XFAIL: *\*' "$f" && xfail=1
  dir="$(cd "$(dirname "$f")" && pwd)"; abs="$dir/$(basename "$f")"
  t="$TMPROOT/$(echo "$f" | tr '/' '_').tmp"
  script="$TMPROOT/run.sh"
  {
    echo 'set -o pipefail'
    echo 'not() { if "$@"; then return 1; else return 0; fi; }'
    echo "FileCheck() { \"$FILECHECK\" \"\$@\"; }"
    grep -E '^[#/;]+ *RUN:' "$f" | sed -E 's/^[#\/;]+ *RUN: *//' | while IFS= read -r line; do
      line="${line//%kleaver/$KLEAVER}"
      line="${line//%s/$abs}"
      line="${line//%S/$dir}"
      line="${line//%p/$dir}"
      line="${line//%t/$t}"
      echo "$line || exit 1"
    done
  } > "$script"
  (cd "$TMPROOT" && bash "$script") >"$TMPROOT/out.log" 2>&1
  rc=$?
  if { [ $rc -eq 0 ] && [ $xfail -eq 0 ]; } || { [ $rc -ne 0 ] && [ $xfail -eq 1 ]; }; then
    passed=$((passed+1)); echo "PASS $f"
  else
    failed=$((failed+1)); echo "FAIL $f"; sed 's/^/    /' "$TMPROOT/out.log" | tail -20
  fi
done < <(find test -name '*.kquery' | LC_ALL=C sort)

emit_ctrf "klee-kleaver-lit" "$passed" "$failed" "$skipped"
