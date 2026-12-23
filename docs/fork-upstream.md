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

## Branches

| Branch | Purpose |
| --- | --- |
| `develop` | Read-only mirror of upstream `develop`. It only takes upstream changes; no fork work lands here. It is not the GitHub default branch; `crossmx-development` is. |
| `crossmx-development` | All fork work. Feature and fix branches merge here, and upstream is merged in from `develop`. |
| `crossmx-releases` | Release branch. `crossmx-development` merges into it when a release is cut. |

Fork branches use the `crossmx-*` prefix. Kaneo ticket branches use
`<IDENTIFIER>/<short-description>`, for example `RST-5/host-test-harness`.

To follow upstream:

1. Fast-forward `develop` to upstream `develop`.
2. Merge `develop` into `crossmx-development` with a merge commit, then run the
   fork checks below on `crossmx-development`.

`README.md` is the fork's own. `.gitattributes` keeps it when upstream changes
its README, but Git needs this driver set once per clone, or the merge conflicts:

```sh
git config merge.ours.driver true
```

A manual run of the fork checks with `upstream_merge` test-merges the latest
upstream release tag and upstream `develop` first, as an early warning.

### Merged branches are deleted

Once a pull request merges, its head branch is deleted. The repository setting
"Automatically delete head branches" does this on GitHub; delete the local
branch too. Only `develop`, `crossmx-development` and `crossmx-releases` stay
long-lived.

## Releases

Releases are cut from `crossmx-releases` and built locally, not by
`Compile Release`, which is disabled on the fork.

- `crossmx-vX.Y.Z`: the first stable release on an upstream version. `X.Y.Z` is
  that upstream version (`[crosspoint] version` in `platformio.ini`).
- `crossmx-vX.Y.Z.N`: a later stable release on the same upstream version. `N`
  is the fork revision and starts at 1: `crossmx-v2.1.0`, `crossmx-v2.1.0.1`,
  `crossmx-v2.1.0.2`. A new upstream version starts again without a revision
  (`crossmx-v2.2.0`).
- `crossmx-dev-<hash>`: a development build, marked as a prerelease. `<hash>`
  is the first 5 characters of the release commit.

Set the version for a build in an uncommitted `platformio.local.ini`:

```ini
[crosspoint]
version = crossmx-dev-02aea
```

Build `gh_release` (X4 and X3) and `x4pro-gh_release` (X4 Pro). Attach
`<tag>-x3-x4.bin`, `<tag>-x4pro.bin` and `<tag>-SHA256SUMS.txt` to the release.
The tag, the `version` value and the asset names must match exactly, because the
device uses them to find updates.

### X3 note in the release notes

Every release and dev build that contains Statistics v2 (epic SV2-1) has this
line in its notes, until the X3 is tested:

> X3: the wake sync ("Catching up" page) is untested. Hardware tests cover the
> X4 and the X4 Pro only.

### Updates on the device

X4, X3 and X4 Pro fork builds check the latest release of
`elvisgastelum/crossmx-reader`, never upstream, and download
`<tag>-x3-x4.bin` or `<tag>-x4pro.bin`. GitHub leaves prereleases out of
"latest", so only stable releases are found; do not mark a dev build as latest.

- Versions are compared by upstream `X.Y.Z` first, then by fork revision. A
  missing revision counts as 0. Only a strictly newer release is offered.
- A tag that is not exactly `crossmx-vX.Y.Z` or `crossmx-vX.Y.Z.N` is never
  offered, so an upstream version (`2.2.0`) never replaces a fork build.
- Only a stable build is offered updates. A `crossmx-dev-<hash>` build never is:
  hashes have no order. The same goes for `default` and `x4pro` builds, whose
  version ends in `-dev-<branch>-<sha>`, and for release candidates. Flash those
  by hand.
- `crossmx-v2.1.0` and older do not have this check. Flash the first release
  that has it by hand once; later releases then arrive over the air.

The rules are in `src/network/ForkOta.h`, tested by
`test/ota_version/ForkOtaTest.cpp`. `CROSSMX_FORK_OTA` in `platformio.fork.ini`
turns them on. The hooks in `src/network/OtaUpdater.cpp` are marked
`// crossmx: fork-ota` and keep the upstream code in `#else`. The `-rs-off` envs
turn the flag off, and other board envs leave it undefined; those builds use the
upstream check. The hook checker does not cover this flag, so check these hooks
by hand after an upstream merge that changes that file.

## Fork checks

CI runs only by hand. On the fork, the upstream workflows that run on every
pull request are disabled in the repository settings, not in their files, so
upstream merges stay free of conflicts:

- `CI (build)` (`.github/workflows/ci.yml`)
- `PR Formatting` (`.github/workflows/pr-formatting-check.yml`)
- `PR firmware links` (`.github/workflows/pr-firmware-links.yml`, which runs
  after `CI (build)`)

With `CI (build)` off, its `clang-format` and `cppcheck` jobs run nowhere on the
fork. Run them locally before a pull request (`bin/clang-format-fix`,
`pio check`), or turn the workflow back on:
`gh workflow enable "CI (build)" --repo elvisgastelum/crossmx-reader`.
`Compile Release` (`release.yml`) is disabled too: fork releases are built
locally (see Releases). `Compile Release Candidate` stays manual.

The fork-owned workflow `.github/workflows/upstream-check.yml` (`Fork checks`)
runs only on `workflow_dispatch`. Its logic lives in
`scripts/upstream_merge_check.sh`, so every check also runs locally. Run it:

- after merging `develop` into `crossmx-development`, to check that everything
  still works;
- before cutting a release candidate with `Compile Release Candidate`
  (`release_candidate.yml`) for a hardware test.

```sh
gh workflow run "Fork checks" --repo elvisgastelum/crossmx-reader --ref <branch>
gh workflow run "Fork checks" --repo elvisgastelum/crossmx-reader --ref <branch> -f upstream_merge=true
```

Every run does:

- **size-check** (X4 `default` and X4 Pro `x4pro`): builds the flag-on env, the
  flag-off env (`default-rs-off`, `x4pro-rs-off`) and the same upstream env at
  the upstream base. It prints flash, RAM and image size for each, and runs the
  size check.
- **tests**: runs `scripts/check_crossmx_hooks.sh`, the strings test
  (`test/test_crossmx_strings.py`), the `reading_stats` host tests and then the
  full host test suite.

With the `upstream_merge` input set:

- **upstream-merge**: merges the latest upstream release tag, and separately
  upstream `develop`, into a copy of the chosen branch inside the runner. It
  then runs all the checks above on each result. On a conflict or a failed
  check it opens an issue titled "Upstream merge check failed" on this fork, or
  comments on the open one. This job has `issues: write`; no job can push.

The workflow file lives on `crossmx-development`, the default branch, and not
on `develop`, so the Actions tab lists it. Start it there or with
`gh workflow run ... --ref <branch>` as above, or run the same checks locally
(below).

### Size check rule

A flag-off build must stay as close to upstream as possible. The check fails
when the flag-off `firmware.bin` is larger than the upstream `firmware.bin` by
more than the recorded string bytes plus the recorded code growth plus 512 bytes
(plan decision 37).

- **Upstream base**: the newest upstream commit the checked commit contains,
  `git merge-base HEAD <upstream develop> <latest release tag>`. Both sides are
  built with the same env name (`default` or `x4pro`); the upstream tree has no
  `platformio.fork.ini`, so its env is plain upstream.
- **Recorded string bytes**: read from the `- Total: ... **N B** added.` line in
  `src/readingstats/hooks/i18n.md`. For example, 15,208 B gives
  15,720 B before the code growth below.
  Keep that line a list item: the hook checker reads every table in
  `src/readingstats/hooks/*.md` as hook rows.
- **Recorded code growth**: read from the `- Accepted code growth: **N B**` line
  in the same file; no line counts as 0. It is code that must ship with the flag
  off, such as the epic APC-1 sync and sleep code shared with `lib/`. For
  example, 2,304 B and 15,208 B string bytes give a limit of
  15,208 + 2,304 + 512 = 18,024 B.
- **Growth**: flag-off `firmware.bin` size minus upstream `firmware.bin` size,
  in bytes.

Release envs (`gh_release`, `x4pro-gh_release` and the RC envs) build with the
flags on and have no flag-off twin, so the size check covers the dev envs only.

The string bytes are an accepted exception: `STR_RS_*` strings ship also with
the flag off. [src/readingstats/README.md](../src/readingstats/README.md#string-flash-exception)
explains why, and it also holds the state-file versions, the rollback note and
the final hardware checklist.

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
scripts/upstream_merge_check.sh tests         # hook checker, strings test, full host tests
scripts/upstream_merge_check.sh board default # flag on/off + upstream build, size check
scripts/upstream_merge_check.sh board --flag-off-only default   # flag off + upstream only
scripts/upstream_merge_check.sh merge         # upstream test-merge, all checks
scripts/upstream_merge_check.sh merge --only develop --skip-builds   # quick merge test
```

`board` builds your working tree as it is, including uncommitted changes. A
`platformio.local.ini` applies to the fork builds but not to the upstream build,
so the script warns when one exists. `merge` tests the committed `HEAD`;
uncommitted changes are not included. A `board` run builds up to three firmware
images; each takes a few minutes.

## Fork fixes to upstream code

A few fixes, small additions and the CrossMX logo and name change upstream code
in place, with no crossmx flag and no hook: code in `lib/` cannot see the fork
flag, and every fork build shows the CrossMX logo and name. These changes are
never sent upstream. `scripts/check_crossmx_hooks.sh` still passes; they add no
hook.

| Fix | Where | Effect |
| --- | --- | --- |
| `trustedtime::syncNow()` false failure | `lib/TrustedTime/TrustedTime.cpp` | Returns true after a good SNTP sync. |
| `HalClock::setUtc()` added | `lib/hal/HalClock.h`, `lib/hal/HalClock.cpp` | Writes the RTC chip with no blocking NTP wait. |
| `trustedtime::init()` option | `lib/TrustedTime/TrustedTime.h`, `lib/TrustedTime/TrustedTime.cpp` | Off by default. With it, the floor is restored into the clock only when the clock was lost, and `init()` returns true then. |
| `HalPowerManager::readBatteryLevel()` added | `lib/hal/HalPowerManager.h`, `lib/hal/HalPowerManager.cpp` | Reads the battery level in 1% steps; the level shown on screen is unchanged. |
| Shared Wi-Fi join | `src/network/WifiJoin.h`, `src/network/WifiJoin.cpp`, used by `src/main.cpp` and `src/activities/network/WifiSelectionActivity.cpp` | One stoppable join of a saved network replaces the copies in the callers. |
| No random SNTP delay | `platformio.ini` | `CONFIG_LWIP_SNTP_STARTUP_DELAY=n` in the C3 envs: the first time request goes out at once. |
| Upload timestamp | `lib/KOReaderSync/KOReaderSyncClient.h`, `lib/KOReaderSync/KOReaderSyncClient.cpp` | `updateProgress()` can return the server's timestamp of the stored record. Optional; the request is unchanged. |
| Sleep that keeps the clock | `lib/hal/HalPowerManager.h`, `lib/hal/HalPowerManager.cpp` | `prepareClockSleep()` holds the pins and arms the timer; without it `startDeepSleep()` is the battery cut of upstream. `restoreLatch()` and `releaseParkedPins()` do nothing unless the last sleep kept the clock. A flag-off build calls none of them, so the linker drops them. |
| Timer wake and confirmed X4 | `lib/hal/HalGPIO.h`, `lib/hal/HalGPIO.cpp` | `WakeupReason::Timer`, `isTimerWake()`, `isCrashRestart()`, `isConfirmedX4()`, `begin(false)` and `continueAsPowerButtonWake()`, which takes the time of the press: `verifyPowerButtonWakeup()` then counts the hold from there. No timer is armed unless `src/` asks, and `begin()` and the hold check of any other wake work as upstream. |
| Sync engine made public | `src/sync/SyncEngine.h`, `src/sync/SyncEngine.cpp` | `syncExtensions`, `fetchProgress` and `compareRemote` are callable from the wake sync. The caller of `compareRemote` holds the render lock and a frame buffer loan. |
| Sync at sleep reports its result | `src/sync/SyncOnSleep.cpp`, `src/sync/SyncEngine.h` | `syncOnSleep()` returns whether the position is settled. A flag-on build also keeps a further position for the next open of the book. A flag-off build ignores the result; the requests are unchanged. Test: `test/reading_stats/sync/`. |
| Remote position mapping moved | `src/sync/RemotePosition.cpp`, `src/activities/reader/KOReaderSyncActivity.cpp` | The mapping of a remote position to a page moved out of the activity into one function; the activity calls it. |
| Sync-wide request time limit | `lib/KOReaderSync/SyncDeadline.h`, `src/sync/SyncRequest.cpp` | `SyncDeadline::send` caps one sync run. Without a deadline a request behaves as upstream. |
| Automatic Sync on the X4 | `lib/KOReaderSync/KOReaderCredentialStore.h`, `lib/KOReaderSync/KOReaderCredentialStore.cpp` | On a confirmed X4 `syncOnSleep` starts on, and an existing file is switched on once; the marker `autoSyncSet` records it. Other boards load and write the same file as upstream. Flag-off builds do it too. Test: `test/reading_stats/credential_default/`. |
| One way into deep sleep | `src/main.cpp` | `sleepNow()` holds the two calls that three places repeated. A flag-off build does the same work in the same order. |
| CrossMX logo and name | `src/activities/boot_sleep/BootActivity.cpp`, `src/activities/boot_sleep/SleepActivity.cpp`, `scripts/generate_userguide_epub.py`, `USER_GUIDE.md` | The boot screen, the default sleep screen and the user guide cover show the CrossMX logo and name. Flag-off builds show them too. |

`syncNow()` read `sntp_get_sync_status()` in its wait loop and again after it.
The pinned framework returns `COMPLETED` once and then sets the status back to
`RESET` (esp-idf v5.5.5, `components/lwip/apps/sntp/sntp.c:82-95`; the pinned
platform is in `platformio.ini`), so the second read saw `RESET` and the call
reported failure after a successful sync. It now reads the status once per
loop pass and keeps that result.

User-visible effect: the protected-book loan time sync in
`src/activities/reader/EpubReaderActivity.cpp` (the `syncNow(5000)` call near
line 1812) no longer shows the `STR_CLOCK_SYNC_FAIL` popup after a good sync.

Test: `test/reading_stats/trustedtime_sync/`, with an SNTP stub that returns
`COMPLETED` once and then `RESET`.

### Files changed by Statistics v2 (SV2-1)

The epic changed these files outside `src/readingstats/`. Most changes are
hooks behind `CROSSMX_READING_STATS`; their exact lines are in the notes under
`src/readingstats/hooks/`. The third column says what a flag-off build gets.
Test folders are under `test/reading_stats/` unless a path is given.

| File | Change | Flag-off build | Tests |
| --- | --- | --- | --- |
| `src/main.cpp` | The sync at sleep is one call of `sleepSync::run`, also without an open book. The silent wake runs the shared sync. The "Syncing device" page shows on every board, not only the X4. | Same as upstream. | `test/test_sleep_paths.py`; the code it calls: `sleep_sync/`, `silent_sync/`, `wake_splash/`, `wake_route/` |
| `src/sync/SyncOnSleep.cpp` | `syncOnSleep()` returns whether the position is settled, and keeps a further one for the next open of the book. | Has the return value and ignores it. | `sync/` |
| `src/sync/SyncEngine.h`, `src/sync/SyncEngine.cpp` | `syncExtensions` sends no statistics any more. An accepted upload or a handled record also ends the kept question, on every board. `fetchProgress` notes a failed request for the other match method. | Same requests; the result of the second request is kept in a variable. | `sync/`, `wake_sync/`, `pending_question/` |
| `src/sync/WakeDecision.h` | On every board. Smart Sync moves also when the book has no handled record; it never asks. | Empty file. | `wake_sync/` |
| `src/sync/WakeSync.h`, `src/sync/WakeSync.cpp` | On every board. The book sync is a step of the shared process; adds the fetch without a screen and `applyKept`. | Empty file. | `wake_sync/`, `pending_question/` |
| `lib/KOReaderSync/KOReaderCredentialStore.h`, `lib/KOReaderSync/KOReaderCredentialStore.cpp` | Automatic Sync starts on for a confirmed X4 and is switched on once in an older file (`autoSyncSet`). | Has the change too: `lib/` cannot see the flag. | `credential_default/` |
| `src/activities/reader/KOReaderSyncActivity.h`, `src/activities/reader/KOReaderSyncActivity.cpp` | Sync Progress is the book step of the shared process; Back cancels the run. | Same as upstream. | `manual_sync/` (the run; no test compiles the activity) |
| `src/activities/reader/EpubReaderMenuActivity.h`, `src/activities/reader/EpubReaderMenuActivity.cpp` | The "Go back to 38%" row. | Same behavior; a comma was added and lines were rewrapped. | `reader_menu/` |
| `src/activities/reader/EpubReaderActivity.h`, `src/activities/reader/EpubReaderActivity.cpp` | Go back, and the kept question before the book loads. | Same as upstream. | `reader_menu/`, `pending_question/`, `test/test_sleep_paths.py` |
| `src/network/WifiJoin.h` | One comment. | Same as upstream. | `wifi_join/` |
| `lib/I18n/translations/*.yaml` | The upstream key `STR_SYNC_ON_SLEEP` reads "Automatic Sync" in the 12 languages that have it. The new `STR_RS_*` keys are listed in the test; `hooks/i18n.md` describes the block. | Has the new label and the strings. | `test/test_crossmx_strings.py` |

`WakeDecision.h`, `WakeSync.h`, `WakeSync.cpp` and `WifiJoin.h` do not exist
upstream: they are fork files in upstream folders.

The epic plan also named four files that did not need a change:
`src/SettingsList.cpp` and `src/activities/settings/KOReaderSettingsActivity.cpp`
(the row got its new label from the translation key),
`src/activities/ActivityManager.cpp` (Home already opened the hub's activity)
and `src/sync/RemotePosition.cpp` (its row above is from an earlier epic;
tests in `wake_sync/`).

### Kept question at book open

This change is a hook behind the crossmx flag, unlike the fixes above. All
reader hooks are listed in `src/readingstats/hooks/reader.md`.

Before `EpubReaderActivity` (`src/activities/reader/EpubReaderActivity.h` and
`.cpp`) reads the saved page, it applies a position that the sync at sleep or an earlier wake kept
for the book. Smart Sync moves the page. Ask Every Time asks first, and the book
loads after the answer. A flag-off build is unchanged.

Test: `test/reading_stats/pending_question/`.

### CrossMX logo bitmap

`src/images/CrossmxLogo120.h` is built from `src/images/crossmx-logo.svg`;
`src/images/CrossmxLogo120.png` is the same picture for the user guide cover.
The upstream `Logo120.h`, `Logo120.png` and `logo.svg` stay as they are, unused
by the firmware. To rebuild after a change to the drawing, install resvg-py
0.5.0 and Pillow 13.0.0 in a throwaway Python environment outside the
repository, then:

1. Render the SVG at 120 x 120, flatten it on white, and make a pixel black
   when the drawing covers 50 percent or more of it (grey below 128). Save it as
   the 1-bit `CrossmxLogo120.png`.
2. Turn that image 90 degrees counter-clockwise.
3. Write its 1800 bytes (most significant bit first, 0 = black) as the
   `CrossmxLogo120` array.

### `trustedtime::init()` option

`init(true)` is for a clock that keeps running in sleep. It restores the saved
floor into the clock only when the clock was lost (`time()` is before 2025), and
returns true then, so the caller can start a new time span. A running clock below
the floor is left alone: it ran fast and a sync set it back. Without a valid
saved floor it returns false. `init()` works as upstream. `main.cpp` passes
the option only when the clock policy is on.

Test: `test/reading_stats/trustedtime_sync/` and `test/reading_stats/time_step/`.

### `HalClock::setUtc()`

`HalClock::syncFromNTP()` only writes the chip after a blocking SNTP wait of up
to about 5 s. `setUtc(time_t)` writes a UTC epoch to the chip and nothing else,
so a caller that already holds a trusted time can repair an unset chip without
that wait. Unflagged and unused in `lib/` itself; it adds no crossmx hook.

Caller contract:

- Chip only: it returns false when no chip is present, the epoch is outside
  2000-01-01 to 2099-12-31 UTC, or the write fails. Nothing is written for the
  first two, and `HalClock` keeps its state in all three. It has no `time()`
  fallback and does not move the system clock.
- It never starts SNTP and never waits for Wi-Fi.
- Call it from the main task: the write uses the I2C bus.
- On success it drops the read cache, so the next read comes from the chip.

Test: `test/reading_stats/halclock_set_utc/`.

### `HalPowerManager::readBatteryLevel()`

Takes the median of five voltage readings and interpolates between the points of
the SDK's Li-ion curve. The SDK does not expose those points, only a level rounded
to 10%, so they are worked out from the voltages where that level changes, starting
from 3740 mV = 20%. It returns false when the voltage cannot be read. For boards with
the standard cell, such as the X4. An SDK bump that changes the curve fails the test;
check the 3740 mV starting point then.

Test: `test/reading_stats/battery_level/`.

### Sleep that keeps the clock

`lib/hal` cannot see the reading statistics flag, so this code is always
compiled. `src/` asks for it only with the clock policy on, and the HAL honors it
only on a confirmed X4. The pins, the wake and the reasons are in
[hooks/sleep.md](../src/readingstats/hooks/sleep.md#sleep-with-the-clock-running-apc-10).

Test: `test/reading_stats/wake_route/`, which also pins the calls of the upstream
battery cut, and `test/test_sleep_paths.py`.
