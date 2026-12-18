# Reading stats hooks: notes for readers

Hooks that read reading stats depend on the upstream session log in
`src/sync/ReadingSessionLog.cpp`. Its `append()` is declared at
`src/sync/ReadingSessionLog.h:25`. It writes one JSON line per session to
`/.crosspoint/reading_sessions.jsonl`.

The line format is pinned by `test/reading_stats/log_contract/SessionLogContractTest.cpp`.
If that test fails, any hook that reads the log must be updated to match.

This file is Markdown and is not compiled, so firmware output is unaffected.

| File | Line | Why |
| --- | --- | --- |
| test/CMakeLists.txt | 109 | Adds the reading-stats host tests under `test/reading_stats/`. |
