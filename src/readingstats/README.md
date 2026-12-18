# Reading statistics

Fork-only feature of crossmx-reader. Upstream files reach it only through
hooks; see [hooks/README.md](hooks/README.md).

## Build flag

`CROSSMX_READING_STATS` switches the whole feature. `platformio.fork.ini` sets
it with `build_src_flags`, which reaches `src/` only, not `lib/`.

| Env | Flag |
| --- | --- |
| `default` (X4 and X3), `gh_release`, `gh_release_rc` | `1` |
| `x4pro`, `x4pro-gh_release`, `x4pro-gh_release_rc` | `1` |
| `default-rs-off`, `x4pro-rs-off` | `0` |
| every other board env | undefined (off) |

The release and RC envs have no flag-off twin; the two `-rs-off` envs cover
their boards. The `-rs-off` envs set their own `CROSSPOINT_VERSION`
(`<version>-dev-rs-off`), because `scripts/git_branch.py` adds the Git version
only for the upstream env names.

Flag-off build, used to prove the hooks change nothing:

```sh
pio run -e default-rs-off -e x4pro-rs-off
```

`platformio.local.ini` loads after `platformio.fork.ini`, so a personal
override of `build_src_flags` still wins.

## Boards

`env:default` builds one image for the X4 and the X3, so the X3 gets the
feature too. The X3 is untested: hardware tests cover the X4 and the X4 Pro
only.

## State files

Every file the feature writes (logs, caches, snapshots) starts with a version
byte. A reader that finds an unknown version ignores the file and rebuilds it
or starts empty; it never parses an unknown layout. Bump the version whenever
the layout changes. The one exception is the stats upload state, which keeps its
`counter_id` across versions; see [hooks/sync.md](hooks/sync.md).

## Rollback

Turning the flag off removes the feature from the firmware. It does not undo
what was already sent: counters and snapshots on the sync server stay as they
are, and state files stay on the SD card. A later flag-on build reads them
again through the version byte rule above.
