#!/usr/bin/env bash
# Fork checks for crossmx-reader: flag-off size check and upstream merge test.
# See docs/fork-upstream.md. Nothing here pushes; upstream is only fetched.
#
#   scripts/upstream_merge_check.sh base                 print the upstream commit HEAD is built on
#   scripts/upstream_merge_check.sh tests                hook checker, strings test, reading-stats and full CTest
#   scripts/upstream_merge_check.sh board [--flag-off-only] <env> [<sha>]
#                                    build <env> and <env>-rs-off, size check vs upstream <env> at <sha>
#   scripts/upstream_merge_check.sh size-check <base.bin> <rs-off.bin>
#   scripts/upstream_merge_check.sh merge [--only develop|release] [--skip-builds] [--report <file>]
#
# Environment: PIO (default: pio), UPSTREAM_URL, BUILD_DIR (default: build/test),
# KEEP_SCRATCH=1 keeps temp checkouts.
set -euo pipefail

UPSTREAM_URL="${UPSTREAM_URL:-https://github.com/crosspoint-reader/crosspoint-reader.git}"
PIO="${PIO:-pio}"
# Upstream refs are fetched into this private namespace, never into refs/tags or a remote.
REF_NS="refs/upstream-check"
BOARDS="default x4pro"
SIZE_DOC="src/readingstats/hooks/i18n.md"
SIZE_MARGIN=512

ROOT="$(git rev-parse --show-toplevel)"
SCRATCH=""

usage() {
  sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'
}

die() {
  echo "upstream_merge_check: $*" >&2
  exit 2
}

cleanup() {
  if [ -n "$SCRATCH" ] && [ "${KEEP_SCRATCH:-0}" != "1" ]; then
    rm -rf "$SCRATCH"
  fi
  local ref
  for ref in $(git -C "$ROOT" for-each-ref --format='%(refname)' "$REF_NS" 2>/dev/null); do
    git -C "$ROOT" update-ref -d "$ref"
  done
}
trap cleanup EXIT

scratch() {
  if [ -z "$SCRATCH" ]; then
    SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/upstream-check.XXXXXX")"
    echo "scratch: $SCRATCH" >&2
  fi
}

# Write to the GitHub step summary when running in Actions.
summary() {
  if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    printf '%s\n' "$@" >>"$GITHUB_STEP_SUMMARY"
  fi
}

fetch_upstream() {
  git -C "$ROOT" fetch -q --no-tags "$UPSTREAM_URL" \
    "+refs/heads/develop:$REF_NS/heads/develop" \
    "+refs/tags/*:$REF_NS/tags/*"
}

# Newest upstream release tag: X.Y.Z or vX.Y.Z, release candidates excluded.
latest_release_tag() {
  git -C "$ROOT" for-each-ref --format='%(refname:strip=3)' "$REF_NS/tags" |
    { grep -E '^v?[0-9]+\.[0-9]+\.[0-9]+$' || true; } |
    awk '{ v = $0; sub(/^v/, "", v); print v "\t" $0 }' |
    sort -t. -k1,1n -k2,2n -k3,3n |
    tail -n 1 | cut -f2
}

# The newest upstream commit contained in <commit> (resolved in repository <dir>):
# its merge base with upstream develop and the latest release tag together.
upstream_base() {
  local dir="$1" commit="$2" tag develop release
  tag="$(latest_release_tag)"
  [ -n "$tag" ] || die "no upstream release tag found"
  develop="$(git -C "$ROOT" rev-parse "$REF_NS/heads/develop")"
  release="$(git -C "$ROOT" rev-parse "$REF_NS/tags/$tag^{commit}")"
  git -C "$dir" merge-base "$commit" "$develop" "$release"
}

# Detached checkout of <commit> under the scratch dir, with submodules.
checkout() {
  local commit="$1" dir="$2"
  git clone -q --shared --no-checkout "$ROOT" "$dir" &&
    git -C "$dir" checkout -q --detach "$commit" &&
    git -C "$dir" submodule update -q --init --recursive
}

# Recorded string bytes from the "- Total: ... **N B** added." line of SIZE_DOC.
recorded_string_bytes() {
  local doc="$1" line bytes
  [ -f "$doc" ] || die "missing $doc"
  line="$(grep -E '^- Total:' "$doc" | head -n 1 || true)"
  bytes="$(printf '%s\n' "$line" | sed -nE 's/.*\*\*([0-9,]+) B\*\*.*/\1/p' | tr -d ,)"
  [ -n "$bytes" ] || die "no '- Total: ... **N B**' line in $doc"
  echo "$bytes"
}

# Recorded accepted code growth from the "- Accepted code growth: **N B**" line
# of SIZE_DOC. A missing line counts as 0.
recorded_code_bytes() {
  local doc="$1" line bytes
  [ -f "$doc" ] || die "missing $doc"
  line="$(grep -E '^- Accepted code growth:' "$doc" | head -n 1 || true)"
  bytes="$(printf '%s\n' "$line" | sed -nE 's/.*\*\*([0-9,]+) B\*\*.*/\1/p' | tr -d ,)"
  echo "${bytes:-0}"
}

# Fails when <rs-off.bin> is more than the recorded string bytes + the recorded
# code growth + SIZE_MARGIN larger than <base.bin>. The tree that holds SIZE_DOC
# is the current directory.
size_check() {
  local base_bin="$1" off_bin="$2" strings code base off growth limit
  [ -f "$base_bin" ] || die "missing $base_bin"
  [ -f "$off_bin" ] || die "missing $off_bin"
  strings="$(recorded_string_bytes "$SIZE_DOC")" || return 1
  code="$(recorded_code_bytes "$SIZE_DOC")"
  limit=$((strings + code + SIZE_MARGIN))
  base="$(wc -c <"$base_bin" | tr -d ' ')"
  off="$(wc -c <"$off_bin" | tr -d ' ')"
  growth=$((off - base))
  echo "size check: upstream $base B, flag off $off B, growth $growth B, limit $limit B ($strings + $code + $SIZE_MARGIN)"
  summary "Size check \`$(basename "$(dirname "$off_bin")")\`: growth $growth B, limit $limit B"
  if [ "$growth" -gt "$limit" ]; then
    echo "size check FAILED: flag-off firmware grew $growth B, more than $limit B" >&2
    return 1
  fi
}

# Builds <env> in <dir> and prints a stats line. The log stays in the scratch
# dir: PlatformIO may clean all of .pio/build when an env starts.
build_env() {
  local dir="$1" env="$2" log stats
  scratch
  log="$(mktemp "$SCRATCH/build-$env.XXXXXX")"
  echo "build: $env in $dir" >&2
  if ! (cd "$dir" && "$PIO" run -e "$env") >"$log" 2>&1; then
    tail -n 40 "$log" >&2
    echo "build FAILED: $env" >&2
    return 1
  fi
  stats="$(python3 "$ROOT/.github/scripts/firmware-stats.py" "$log" "$env" \
    "$(git -C "$dir" rev-parse HEAD)" "$dir/.pio/build/$env/firmware.bin" "")" || {
    echo "stats FAILED: $env" >&2
    return 1
  }
  echo "stats: $stats"
  summary "- \`$env\`: \`$stats\`"
}

cmd_base() {
  fetch_upstream
  upstream_base "$ROOT" HEAD
}

# quiet <log> <command...>: run a noisy step with its output in <log>. On failure
# print the command, the error lines with some context and the end of the log.
# Warnings flood a host build, so the end of the log alone can hide the error.
quiet() {
  local log="$1" rc=0
  shift
  "$@" >"$log" 2>&1 || rc=$?
  if [ "$rc" -ne 0 ]; then
    echo "upstream_merge_check: '$*' failed with exit code $rc (full output: $log)" >&2
    echo "-- errors:" >&2
    grep -E -A12 '(^FAILED:|: (fatal )?error:|^CMake Error|undefined reference|ld returned)' "$log" | head -n 300 >&2 || true
    echo "-- last 20 lines:" >&2
    tail -n 20 "$log" >&2
  fi
  return "$rc"
}

cmd_tests() {
  local build_dir="${BUILD_DIR:-build/test}" generator=()
  if command -v ninja >/dev/null 2>&1; then
    generator=(-G Ninja)
  fi
  # Callers may run this under ||, where set -e is off: check every step.
  echo "== hook checker"
  scripts/check_crossmx_hooks.sh || return 1
  echo "== strings test"
  python3 -m unittest discover -s test -p 'test_crossmx_strings.py' || return 1
  echo "== reading-stats host tests"
  mkdir -p "$build_dir"
  quiet "$build_dir/configure.log" \
    cmake -S test -B "$build_dir" "${generator[@]+"${generator[@]}"}" -DCMAKE_BUILD_TYPE=Release || return 1
  quiet "$build_dir/build.log" cmake --build "$build_dir" || return 1
  ctest --test-dir "$build_dir/reading_stats" --output-on-failure --no-tests=error || return 1
  echo "== full host test suite"
  ctest --test-dir "$build_dir" --output-on-failure --no-tests=error || return 1
}

# board [--flag-off-only] <env> [<upstream-sha>]: flag on, flag off, and the
# upstream env at <sha>. The fork envs build in the current tree as it is.
cmd_board() {
  local flag_on=1 env base
  if [ "${1:-}" = "--flag-off-only" ]; then
    flag_on=0
    shift
  fi
  [ "$#" -ge 1 ] && [ "$#" -le 2 ] || die "usage: board [--flag-off-only] <env> [<upstream-sha>]"
  env="$1"
  base="${2:-}"
  case " $BOARDS " in
    *" $env "*) ;;
    *) die "board must be one of: $BOARDS" ;;
  esac
  if [ -z "$base" ]; then
    fetch_upstream
    base="$(upstream_base "$ROOT" HEAD)"
  fi
  scratch
  if [ -f platformio.local.ini ]; then
    echo "warning: platformio.local.ini applies to the fork builds but not to the upstream build" >&2
  fi
  summary "### $env (upstream base ${base:0:12})"
  # Callers may run this under ||, where set -e is off: check every step.
  if [ "$flag_on" = "1" ]; then
    build_env "$PWD" "$env" || return 1
  fi
  build_env "$PWD" "$env-rs-off" || return 1
  local base_dir="$SCRATCH/base-$base"
  if [ ! -f "$base_dir/.pio/build/$env/firmware.bin" ]; then
    # A checkout left half done by an earlier failure is cloned again.
    if [ ! -f "$base_dir/.upstream-check-ready" ]; then
      rm -rf "$base_dir"
      checkout "$base" "$base_dir" || return 1
      touch "$base_dir/.upstream-check-ready"
    fi
    build_env "$base_dir" "$env" || return 1
  fi
  size_check "$base_dir/.pio/build/$env/firmware.bin" ".pio/build/$env-rs-off/firmware.bin"
}

# Runs every check in the current directory. Check output goes to stderr;
# stdout is only the names of the failed checks.
run_checks() {
  local skip_builds="$1" base="$2" failed="" env
  (cmd_tests) >&2 || failed="$failed tests"
  if [ "$skip_builds" != "1" ]; then
    for env in $BOARDS; do
      (cmd_board "$env" "$base") >&2 || failed="$failed $env"
    done
  fi
  echo "${failed# }"
}

cmd_merge() {
  local only="" skip_builds=0 report="" targets="" name ref sha wt tree result base
  local failures=0 checked_trees="" body head failed
  while [ "$#" -gt 0 ]; do
    case "$1" in
      --only)
        [ "$#" -ge 2 ] || die "--only needs develop or release"
        only="$2"
        shift 2
        ;;
      --skip-builds)
        skip_builds=1
        shift
        ;;
      --report)
        [ "$#" -ge 2 ] || die "--report needs a file"
        report="$2"
        shift 2
        ;;
      *) die "unknown merge option: $1" ;;
    esac
  done
  case "$only" in
    "") targets="release develop" ;;
    release | develop) targets="$only" ;;
    *) die "--only must be develop or release" ;;
  esac

  fetch_upstream
  scratch
  head="$(git -C "$ROOT" rev-parse HEAD)"
  body="$SCRATCH/report.md"
  {
    echo "Upstream merge check of committed \`${head:0:12}\` against $UPSTREAM_URL."
    if [ -n "${GITHUB_RUN_ID:-}" ]; then
      echo "Run: ${GITHUB_SERVER_URL}/${GITHUB_REPOSITORY}/actions/runs/${GITHUB_RUN_ID}"
    fi
    echo
  } >"$body"

  for name in $targets; do
    if [ "$name" = "release" ]; then
      ref="$(latest_release_tag)"
      [ -n "$ref" ] || die "no upstream release tag found"
      sha="$(git -C "$ROOT" rev-parse "$REF_NS/tags/$ref^{commit}")"
    else
      ref="develop"
      sha="$(git -C "$ROOT" rev-parse "$REF_NS/heads/develop")"
    fi
    echo "== merge upstream $name ($ref, ${sha:0:12})"
    wt="$SCRATCH/merge-$name"
    checkout "$head" "$wt"
    if ! git -C "$wt" -c user.name=upstream-check -c user.email=upstream-check@invalid \
      -c merge.ours.driver=true \
      merge -q --no-ff --no-edit -m "upstream-check: merge $ref" "$sha" >"$SCRATCH/merge-$name.log" 2>&1; then
      result="$(git -C "$wt" diff --name-only --diff-filter=U | tr '\n' ' ')"
      if [ -n "$result" ]; then
        result="merge conflict in: $result"
      else
        result="merge failed: $(tail -n 1 "$SCRATCH/merge-$name.log")"
      fi
      cat "$SCRATCH/merge-$name.log" >&2
      git -C "$wt" merge --abort || true
      failures=$((failures + 1))
    else
      git -C "$wt" submodule update -q --init --recursive
      tree="$(git -C "$wt" rev-parse 'HEAD^{tree}')"
      case " $checked_trees " in
        *" $tree "*)
          result="passed (same tree as an earlier target)"
          ;;
        *)
          base="$(upstream_base "$wt" HEAD)"
          failed="$(cd "$wt" && run_checks "$skip_builds" "$base")"
          if [ -z "$failed" ]; then
            result="passed"
            checked_trees="$checked_trees $tree"
          else
            result="checks failed: $failed"
            failures=$((failures + 1))
          fi
          ;;
      esac
    fi
    echo "result: $result"
    echo "- upstream $name \`$ref\` (\`${sha:0:12}\`): $result" >>"$body"
  done

  if [ "$skip_builds" = "1" ]; then
    echo "- builds and size check skipped (--skip-builds)" >>"$body"
  fi
  cat "$body"
  summary "## Upstream merge check" "" "$(cat "$body")"
  if [ -n "$report" ]; then
    cp "$body" "$report"
  fi
  [ "$failures" -eq 0 ]
}

cd "$ROOT"
case "${1:-}" in
  base)
    [ "$#" -eq 1 ] || die "base takes no arguments"
    cmd_base
    ;;
  tests)
    [ "$#" -eq 1 ] || die "tests takes no arguments"
    cmd_tests
    ;;
  board)
    shift
    cmd_board "$@"
    ;;
  size-check)
    [ "$#" -eq 3 ] || die "usage: size-check <base.bin> <rs-off.bin>"
    size_check "$2" "$3"
    ;;
  merge)
    shift
    cmd_merge "$@"
    ;;
  -h | --help)
    usage
    ;;
  *)
    usage >&2
    exit 2
    ;;
esac
