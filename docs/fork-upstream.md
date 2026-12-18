# Fork and upstream

crossmx-reader (`elvisgastelum/crossmx-reader`) is a fork of CrossPoint Reader
(`crosspoint-reader/crosspoint-reader`). This page explains how the fork
follows upstream and which checks protect it.

## All fork changes stay on the fork

Every fork change stays on `elvisgastelum/crossmx-reader`. No push, pull
request, issue or comment ever goes to upstream
`crosspoint-reader/crosspoint-reader`. Upstream is only fetched.

Add the upstream remote as fetch-only:

```sh
git remote add upstream https://github.com/crosspoint-reader/crosspoint-reader.git
git remote set-url --push upstream no-push
```

With the push URL set to `no-push`, a mistaken `git push upstream` fails.

## Which upstream ref the fork follows

Fork `develop` merges each upstream release tag. A weekly check also
test-merges upstream `develop` as an early warning, so breakage shows up before
the next release.

## Fork checks

`.github/workflows/ci.yml` is the upstream workflow and is not edited. It already
builds every board and runs the host tests. The fork-owned workflow
`.github/workflows/upstream-check.yml` adds only what the fork needs. Its logic
lives in `scripts/upstream_merge_check.sh`, so every check also runs locally.

On a push to `develop`, on every pull request and on `workflow_dispatch`:

- **size-check** (X4 `default` and X4 Pro `x4pro`): builds the flag-off env
  (`default-rs-off`, `x4pro-rs-off`) and the same upstream env at the upstream
  base, prints flash, RAM and image size for each, and runs the size check.
  `ci.yml` already builds the flag-on envs and reports their size.
- **tests**: runs `scripts/check_crossmx_hooks.sh`, the strings test
  (`test/test_crossmx_strings.py`) and the `reading_stats` host tests.

On the weekly schedule (Mondays 06:00 UTC) and on `workflow_dispatch`:

- **upstream-merge**: merges the latest upstream release tag, and separately
  upstream `develop`, into a copy of the checked-out branch inside the runner.
  It then runs all the checks above on each result, with the flag-on builds
  included. On a conflict or a failed check it opens an
  issue titled "Upstream merge check failed" on this fork, or comments on the
  open one. This job has `issues: write`; no job can push.

`schedule` always runs the workflow file on the default branch (`develop`).
`workflow_dispatch` appears only after the file is on the default branch; then
a manual run can pick any branch. So the scheduled run can be checked only after
this workflow reaches `develop`. Scheduled runs also need Actions enabled on the
fork.

### Size check rule

A flag-off build must stay as close to upstream as possible. The check fails
when the flag-off `firmware.bin` is larger than the upstream `firmware.bin` by
more than the recorded string bytes plus 512 bytes (plan decision 37).

- **Upstream base**: the newest upstream commit the checked commit contains,
  `git merge-base HEAD <upstream develop> <latest release tag>`. Both sides are
  built with the same env name (`default` or `x4pro`); the upstream tree has no
  `platformio.fork.ini`, so its env is plain upstream.
- **Recorded string bytes**: read from the `- Total: ... **N B** added.` line in
  `src/readingstats/hooks/i18n.md`. For example, 11,287 B gives a limit of
  11,799 B.
  Keep that line a list item: the hook checker reads every table in
  `src/readingstats/hooks/*.md` as hook rows.
- **Growth**: flag-off `firmware.bin` size minus upstream `firmware.bin` size,
  in bytes.

Release envs (`gh_release`, `x4pro-gh_release` and the RC envs) build with the
flag on and have no flag-off twin, so the size check covers the dev envs only.

## Run the checks locally

The script never pushes. It fetches upstream into the private ref namespace
`refs/upstream-check/*` and deletes those refs when it exits. Merges and
upstream builds happen in temporary clones under `$TMPDIR`; set
`KEEP_SCRATCH=1` to keep them.

You need `git`, `python3`, `cmake` (3.20 or newer; `ninja` is used when
installed) and PlatformIO. `scripts/upstream_merge_check.sh --help` lists every
option.

```sh
export PIO=~/.platformio/penv/bin/pio   # if pio is not on PATH

scripts/upstream_merge_check.sh base          # upstream commit HEAD is built on
scripts/upstream_merge_check.sh tests         # hook checker, strings test, host tests
scripts/upstream_merge_check.sh board default # flag on/off + upstream build, size check
scripts/upstream_merge_check.sh board --flag-off-only default   # what the size-check job runs
scripts/upstream_merge_check.sh merge         # weekly test-merge, all checks
scripts/upstream_merge_check.sh merge --only develop --skip-builds   # quick merge test
```

`board` builds your working tree as it is, including uncommitted changes. A
`platformio.local.ini` applies to the fork builds but not to the upstream build,
so the script warns when one exists. `merge` tests the committed `HEAD`;
uncommitted changes are not included. A `board` run builds up to three firmware
images; each takes a few minutes.
