#!/usr/bin/env bash
# Fork checks for crossmx-reader: 6 MiB image size cap and upstream merge test.
# See docs/fork-upstream.md. Nothing here pushes; upstream is only fetched.
#
#   scripts/upstream_merge_check.sh base                 print the upstream commit HEAD is built on
#   scripts/upstream_merge_check.sh tests                hook checker, strings and size guard tests, full CTest
#   scripts/upstream_merge_check.sh board [--flag-off-only] <env> [<sha>]
#                                    build <env> and <env>-rs-off, 6 MiB cap; upstream <env> at <sha> for info
#   scripts/upstream_merge_check.sh size-check <base.bin> <img.bin>   6 MiB cap; upstream growth for info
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
# Same number as scripts/firmware_size_guard.py.
FIRMWARE_SIZE_CAP=6291456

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

# Fails when <image> is over FIRMWARE_SIZE_CAP. Exactly the cap passes.
check_cap() {
  local label="$1" image="$2" size
  size="$(wc -c <"$image" | tr -d ' ')"
  if [ "$size" -gt "$FIRMWARE_SIZE_CAP" ]; then
    echo "size cap FAILED: $label image is $size B, over the $FIRMWARE_SIZE_CAP B cap" >&2
    summary "- size cap FAILED: \`$label\` image is $size B, over the $FIRMWARE_SIZE_CAP B cap"
    return 1
  fi
  echo "size cap: $label image $size B, cap $FIRMWARE_SIZE_CAP B, headroom $((FIRMWARE_SIZE_CAP - size)) B"
}

# Prints the growth of <img.bin> over <base.bin>. Information only: never fails.
compare_upstream() {
  local base_bin="$1" img_bin="$2" file base img label
  for file in "$base_bin" "$img_bin"; do
    if [ ! -f "$file" ]; then
      echo "upstream comparison unavailable: missing $file"
      summary "Upstream comparison unavailable: missing \`$file\`"
      return 0
    fi
  done
  base="$(wc -c <"$base_bin" | tr -d ' ')"
  img="$(wc -c <"$img_bin" | tr -d ' ')"
  label="$(basename "$(dirname "$img_bin")")"
  echo "upstream comparison (information only): upstream $base B, image $img B, growth $((img - base)) B"
  summary "Upstream comparison \`$label\` (information only): growth $((img - base)) B"
  return 0
}

# Builds <env> in <dir> and prints a stats line. The log stays in the scratch
# dir: PlatformIO may clean all of .pio/build when an env starts.
build_env() {
  local dir="$1" env="$2" capped="${3:-}" log stats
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
  if [ -n "$capped" ]; then
    check_cap "$env" "$dir/.pio/build/$env/firmware.bin" || return 1
  fi
}

cmd_base() {
  fetch_upstream
  upstream_base "$ROOT" HEAD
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
  echo "== wireless update script test"
  python3 -m unittest discover -s test -p 'test_wireless_update_script.py' || return 1
  echo "== firmware size guard test"
  python3 -m unittest discover -s test -p 'test_firmware_size_guard.py' || return 1
  echo "== PlatformIO wireless upload hook test"
  python3 -m unittest discover -s test -p 'test_pio_wireless_upload.py' || return 1
  echo "== reading-stats host tests"
  cmake -S test -B "$build_dir" "${generator[@]+"${generator[@]}"}" -DCMAKE_BUILD_TYPE=Release >/dev/null || return 1
  cmake --build "$build_dir" >/dev/null || return 1
  ctest --test-dir "$build_dir/reading_stats" --output-on-failure --no-tests=error || return 1
  echo "== full host test suite"
  ctest --test-dir "$build_dir" --output-on-failure --no-tests=error || return 1
}

# board [--flag-off-only] <env> [<upstream-sha>]: flag on and flag off, each
# held to the size cap, then the upstream env at <sha> for comparison only.
# The fork envs build in the current tree as it is.
cmd_board() {
  local flag_on=1 env base="" given=""
  if [ "${1:-}" = "--flag-off-only" ]; then
    flag_on=0
    shift
  fi
  [ "$#" -ge 1 ] && [ "$#" -le 2 ] || die "usage: board [--flag-off-only] <env> [<upstream-sha>]"
  env="$1"
  given="${2:-}"
  case " $BOARDS " in
    *" $env "*) ;;
    *) die "board must be one of: $BOARDS" ;;
  esac
  scratch
  if [ -f platformio.local.ini ]; then
    echo "warning: platformio.local.ini applies to the fork builds but not to the upstream build" >&2
  fi
  # Callers may run this under ||, where set -e is off: check every step.
  if [ -n "$given" ]; then
    base="$given"
  elif ! { fetch_upstream && base="$(upstream_base "$ROOT" HEAD)"; }; then
    base=""
  fi
  summary "### $env (upstream base ${base:0:12})"
  if [ "$flag_on" = "1" ]; then
    build_env "$PWD" "$env" capped || return 1
  fi
  build_env "$PWD" "$env-rs-off" capped || return 1
  # The upstream comparison is information only: it never fails the board.
  if [ -z "$base" ]; then
    echo "upstream comparison unavailable: upstream base not found"
    summary "Upstream comparison unavailable: upstream base not found"
    return 0
  fi
  local base_dir="$SCRATCH/base-$base"
  if [ ! -f "$base_dir/.pio/build/$env/firmware.bin" ]; then
    # A checkout left half done by an earlier failure is cloned again.
    if [ ! -f "$base_dir/.upstream-check-ready" ]; then
      rm -rf "$base_dir"
      if ! checkout "$base" "$base_dir"; then
        echo "upstream comparison unavailable: checkout of ${base:0:12} failed"
        summary "Upstream comparison unavailable: checkout of \`${base:0:12}\` failed"
        return 0
      fi
      touch "$base_dir/.upstream-check-ready"
    fi
    if ! build_env "$base_dir" "$env"; then
      echo "upstream comparison unavailable: upstream build of $env failed"
      summary "Upstream comparison unavailable: upstream build of \`$env\` failed"
      return 0
    fi
  fi
  compare_upstream "$base_dir/.pio/build/$env/firmware.bin" ".pio/build/$env-rs-off/firmware.bin"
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
    [ "$#" -eq 3 ] || die "usage: size-check <base.bin> <img.bin>"
    compare_upstream "$2" "$3"
    if [ -f "$3" ]; then
      check_cap "$3" "$3"
    fi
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
