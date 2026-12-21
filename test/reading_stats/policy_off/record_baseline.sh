#!/usr/bin/env bash
# Writes Baseline.inc: the output of Scenarios.cpp on commit 69c6f563, the last one before "Keep clock during
# sleep". It builds that commit's own src/, lib/ and scripts/ (git archive, in a temp dir that is removed on exit)
# with FirmwareBaseline.cpp, which mirrors that commit's src/main.cpp, and the test stubs of this working tree.
# freeink-sdk is the same pin in both trees, so the working tree's copy is used.
#
# The commit is fixed below and the current source is never built. Do not change COMMIT to record a new baseline;
# when the test fails the code changed behavior, so fix the code, not Baseline.inc.
#
# Usage: record_baseline.sh <ArduinoJson src dir | CMake build dir of test/>   (env CXX: the compiler, default c++)
set -euo pipefail

COMMIT=69c6f5631c3596cb7e3605f5199bd1217483a68d

here="$(cd "$(dirname "$0")" && pwd)"
repo="$(git -C "$here" rev-parse --show-toplevel)"
stubs="$here/.."
sdk="$repo/freeink-sdk/libs/hardware"
cxx="${CXX:-c++}"

json=""
for candidate in "${1:-}" "${1:-}/_deps/arduinojson-src/src" "${1:-}/_deps/arduinojson-src"; do
  if [ -f "$candidate/ArduinoJson.h" ]; then json="$candidate"; break; fi
done
if [ -z "$json" ]; then
  echo "usage: $0 <ArduinoJson src dir | CMake build dir of test/>" >&2
  exit 2
fi

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
base="$work/base"
mkdir -p "$base" "$work/obj" "$work/i18n"
git -C "$repo" archive "$COMMIT" src lib scripts | tar -x -C "$base"

# The strings of that commit, as date/CMakeLists.txt makes them.
python3 "$base/scripts/gen_i18n.py" "$base/lib/I18n/translations" "$work/i18n" --builtin-langs en,es,fr >/dev/null
cp "$base/lib/I18n/I18n.h" "$base/lib/I18n/I18n.cpp" "$work/i18n/"

cat >"$work/RecordMain.cpp" <<'EOF'
#include <cstdio>

#include "Scenarios.h"

int main() {
  for (const std::string& line : policyOffScenarios()) std::printf("%s\n", line.c_str());
  return 0;
}
EOF

# The include order of ../CMakeLists.txt, with the source of the baseline commit.
includes=(
  "$here" "$here/stubs"
  "$stubs/wake_route/stubs" "$stubs/clock_policy/stubs" "$stubs/clock_display/stubs" "$stubs/drift_log/stubs"
  "$stubs/battery_level/stubs" "$stubs/held/stubs" "$stubs/wifi_join/stubs" "$stubs/trustedtime_sync/stubs"
  "$stubs/harness/http" "$stubs/harness" "$base/lib/hal"
  "$base/src/readingstats" "$base/src/readingstats/dating" "$base/src/readingstats/time" "$base/src/activities/reader"
  "$sdk/BatteryMonitor/include" "$sdk/BoardConfig/include" "$sdk/PowerManager/include"
  "$work/i18n"
  # rs_harness
  "$base/src" "$base/lib/Memory" "$base/lib/Utf8" "$base/lib/KOReaderSync" "$json" "$base" "$base/lib"
)
flags=(-std=c++20 -O1 -w -DCROSSMX_HOST_TEST=1 -DCROSSMX_READING_STATS=1 -DFREEINK_DEVICE_X4=1 -DFREEINK_DEVICE_X3=1
  -DESP_IDF_VERSION_MAJOR=5)
for dir in "${includes[@]}"; do flags+=("-I$dir"); done

sources=(
  "$work/RecordMain.cpp" "$here/Scenarios.cpp" "$here/FirmwareBaseline.cpp" "$here/Hardware.cpp"
  "$work/i18n/I18n.cpp" "$work/i18n/I18nStrings.cpp"
  "$sdk/BatteryMonitor/src/BatteryMonitor.cpp"
  "$base/lib/hal/HalGPIO.cpp" "$base/lib/hal/HalPowerManager.cpp" "$base/lib/Utf8/Utf8.cpp"
  "$base/src/activities/reader/ReaderSession.cpp"
  "$base/src/readingstats/ClockDisplay.cpp" "$base/src/readingstats/DateFormat.cpp"
  "$base/src/readingstats/LocalStats.cpp" "$base/src/readingstats/PageSidecar.cpp"
  "$base/src/readingstats/SessionLogReader.cpp" "$base/src/readingstats/StatsCache.cpp"
  "$base/src/readingstats/StatsMath.cpp"
  "$base/src/readingstats/dating/Dating.cpp" "$base/src/readingstats/dating/UploadDating.cpp"
  "$base/src/readingstats/held/HeldSessions.cpp" "$base/src/readingstats/session/SessionStamp.cpp"
  "$base/src/readingstats/time/DeviceTime.cpp" "$base/src/readingstats/time/ManualClock.cpp"
  "$base/src/readingstats/time/ManualSet.cpp" "$base/src/readingstats/time/NetworkTime.cpp"
  "$base/src/readingstats/time/TimeSource.cpp" "$base/src/readingstats/time/TimeState.cpp"
  "$base/src/readingstats/ui/ClockSetModel.cpp"
  "$base/src/sync/ReadingSessionLog.cpp" "$base/src/sync/SyncRequest.cpp"
)

objects=()
pids=()
i=0
for source in "${sources[@]}"; do
  objects+=("$work/obj/$i.o")
  "$cxx" "${flags[@]}" -c -o "$work/obj/$i.o" "$source" &
  pids+=($!)
  if [ "${#pids[@]}" -ge 4 ]; then
    wait "${pids[0]}"
    pids=("${pids[@]:1}")
  fi
  i=$((i + 1))
done
for pid in "${pids[@]}"; do wait "$pid"; done
"$cxx" "${objects[@]}" -o "$work/record"

"$work/record" >"$work/lines.txt"

{
  echo "// The clock flow with \"Keep clock during sleep\" off, as it ran on commit 69c6f563 (before the setting)."
  echo "// Made by record_baseline.sh: Scenarios.cpp built against that commit's src/ and lib/, one line per result."
  echo "// Never edit by hand. Never regenerate from the current code: when PolicyOffTest fails the code changed"
  echo "// behavior, so fix the code. Included by PolicyOffTest.cpp as the elements of an array."
  python3 - "$work/lines.txt" <<'EOF'
import sys
for line in open(sys.argv[1], encoding="ascii").read().split("\n")[:-1]:
    print('"' + line.replace("\\", "\\\\").replace('"', '\\"') + '",')
EOF
} >"$here/Baseline.inc"
echo "wrote $(grep -c '^"' "$here/Baseline.inc") lines to $here/Baseline.inc"
