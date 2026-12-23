# Reading stats host tests

Host CTest tests for the reading-statistics work in the crossmx fork. They build on the
developer machine, not on the device.

## Parts

- `harness/` holds header-only host stubs: in-memory HalStorage files, HalClock, TrustedTime,
  esp_mac, PersistableStore, KOReaderCredentialStore, SecureHttpClient (never touches the
  network), HalMemory and Logging. `harness/` comes first on the include path, so its stubs
  shadow the real headers (for example `lib/KOReaderSync/KOReaderCredentialStore.h`).
- The `rs_session_log` library compiles the real, unchanged `src/sync/ReadingSessionLog.cpp`,
  `src/sync/SyncRequest.cpp` and `lib/Utf8/Utf8.cpp`.
- `log_contract/` pins the line format of `/.crosspoint/reading_sessions.jsonl`.
- `harness/ui/` holds declaration-only stubs for device-only headers (Arduino, FreeRTOS,
  GPIO, HalDisplay, HalGPIO). Targets that need them list it first in `INCLUDES` (see `headers/CMakeLists.txt`).
- `headers/` compiles the unchanged Home and theme headers and pins the values later
  stories rely on.
- `manual_clock/` tests the manual clock offset (storage, time state, clock display) and a manual set over
  the held store and dating.
- `clock_policy/` tests the clock policy: the setting AND a confirmed X4.
- `seen_records/` tests the file of handled server records: layout, other versions, the book limit and power cuts.
- `pending_position/` tests the file of the pending remote position and Go back: its lifetime, damaged files, power
  cuts, and that the session log and upload state stay untouched.
- `pending_question/` tests the question kept by an earlier wake, asked when its book opens: the box, both answers, no
  request, Smart Sync, another book, old presses and the fit in both orientations.
- `credential_default/` runs the real credential store: Sync Behavior of a new install, an old file and a bad value.
- `wake_sync/` tests the book sync of the "Syncing device" page at wake, also as the book step of the shared process:
  phase order, the time limit, the checks before each phase, moves with Go back, questions and kept questions.
- `sync_process/` tests the shared sync process with fake steps and a fake clock: order, limits, stop, needs, one join.
- `clock_step/` tests the clock step in the real shared process: when each board asks for the time, its results, one join, the chip write, Automatic Sync off.
- `policy_off/` runs the clock flow with "Keep clock during sleep" off and compares it with `Baseline.inc`, the output
  of the same scenarios on commit 69c6f563 (from before the setting). `record_baseline.sh` made that file from that
  commit only. When the test fails, the code changed behavior: fix the code, not the file.
- `book_stats/` tests the Book Stats chart, title block and rows, and runs the real screen over stub UI headers.
- `timeline/` tests the timeline store: days, caps, truncation, heap, and that it writes nothing. It also tests the
  Timeline screen: its texts, the summary and pages of a week, the steps from book to book, and the drawing.
- `date/` tests `src/readingstats/DateFormat` against the real generated I18n strings.

## Add a test

Create `test/reading_stats/<story_folder>/CMakeLists.txt` and call:

```cmake
rs_add_test(<Name> SOURCES <files...> [READING_STATS 0|1] [INCLUDES <dirs...>] [LIBS <targets...>])
```

Every direct subfolder with a `CMakeLists.txt` is added automatically, in sorted order,
except `harness/`. You do not need to edit the parent `CMakeLists.txt`.

## Flags

- Every test gets `CROSSMX_HOST_TEST=1`.
- `CROSSMX_READING_STATS` is 1 by default.
- To test the feature-off build, add a second target:

```cmake
rs_add_test(MyFeatureOffTest SOURCES MyFeatureTest.cpp READING_STATS 0)
```

Guard feature code like this, so it costs nothing when off:

```cpp
#if CROSSMX_READING_STATS
  // feature code
#else
  // empty or fallback path
#endif
```

## Run

```sh
cmake -S test -B build/test && cmake --build build/test -j
ctest --test-dir build/test -R SessionLogContract --output-on-failure
```

Run everything with `ctest --test-dir build/test`.

## Log contract

`SessionLogContractTest` checks the field names and their order:
`doc,start,secs,tz,from,to,title,path`, plus `clk` last only when the start time came from
the clock chip. It does not check timestamp values. `tz` depends on the host time zone, so
only its type is checked.

The order comes from `src/sync/ReadingSessionLog.cpp`, which writes `title` before `path`.
The comment in `ReadingSessionLog.h` says otherwise; the code is the source of truth.
