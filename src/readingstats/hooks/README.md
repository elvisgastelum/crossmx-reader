# Reading-stats hooks

A hook is a change to an upstream file that the reading-stats feature needs.
Every hook is switched by one build flag, `CROSSMX_READING_STATS`, so a
flag-off build behaves like upstream. `scripts/check_crossmx_hooks.sh` checks
the rules below; run it before committing a hook.

## Rules

1. **C/C++ hooks** carry the comment `// crossmx: reading-stats` and sit inside
   an `#if` or `#elif` that names the flag by value:

   ```cpp
   #if CROSSMX_READING_STATS  // crossmx: reading-stats
   ReadingStats::onPageTurn(book);
   #endif
   ```

   The marker may be on the `#if` line or on any line inside the block,
   including its `#else` branch. A test-only friend line may use
   `#if CROSSMX_READING_STATS || defined(CROSSMX_HOST_TEST)`. C/C++ hooks
   belong under `src/` or `test/`: `build_src_flags` does not reach `lib/`,
   so the flag is undefined there even in flag-on builds.

2. **Never test whether the flag is defined.** `#ifdef`, `#ifndef` and
   `defined(CROSSMX_READING_STATS)` are errors: the flag-off envs define it as
   `0`, and boards without the feature leave it undefined. Plain `#if` treats
   both as off.

3. **Feature files.** Every C/C++ file under `src/readingstats/` is wrapped in
   one `#if CROSSMX_READING_STATS ... #endif` with no `#else` or `#elif`
   branch. Only blank lines, comments and `#pragma once` may sit outside it,
   so a flag-off build compiles nothing.

4. **Non-C/C++ hooks** are allowed only in `platformio.ini` and
   `test/CMakeLists.txt`, which cannot use `#if`. Mark them with a full-line
   `# crossmx: reading-stats` comment. The checker verifies only the comment
   and its fragment row; review must check that the change is safe with the
   flag off. A marker in any other file type is an error.

   **Translation files** (`lib/I18n/translations/*.yaml`) cannot hold
   comments: `scripts/gen_i18n.py` rejects them. There the hook is the
   `STR_RS_*` key block itself. It must be one block at the end of the file
   (only `STR_RS_*` keys and blank lines after the first one), and its first
   key line is the marker that needs a fragment row.

5. **Every marker has one fragment row**, and every row points at a marker.

The checker does not look for markers in fork-owned files:
`src/readingstats/`, `platformio.fork.ini`, the checker itself and Markdown
files. Rules 2 and 3 still apply to `src/readingstats/`. It also fails if
upstream `platformio.ini` starts using `build_src_flags`, because the fork
file would replace that value silently.

## Fragments

Each story that adds hooks owns one fragment file, `src/readingstats/hooks/<area>.md`,
so parallel stories never edit the same file. A fragment holds one Markdown
table:

```markdown
| File | Line | Why |
| --- | --- | --- |
| src/main.cpp | 120 | Starts the stats service after storage is mounted. |
```

- **File**: repository-relative path of the upstream file.
- **Line**: the line that holds the marker comment.
- **Why**: one sentence on what the hook does.

When an upstream merge or another hook moves a marker, the checker reports the
stale row; update its line number. This is the cost of exact line numbers:
every merge that shifts lines above a hook turns the check red until the row
is fixed.

## Commands

```sh
scripts/check_crossmx_hooks.sh          # check every hook, exit 1 on a violation
scripts/check_crossmx_hooks.sh --list   # print HOOKS.md built from the fragments
```

See [build.md](build.md) for the build hook and
[../README.md](../README.md) for the flag and the flag-off build.
