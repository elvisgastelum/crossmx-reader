"""Check how src/ enters deep sleep and the order of the start of setup()."""

from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "src/main.cpp").read_text()
SETUP = MAIN[MAIN.index("\nvoid setup() {") :]


def in_order(text, *parts):
    at = -1
    for part in parts:
        found = text.find(part, at + 1)
        assert found >= 0, f"missing or out of order: {part}"
        at = found


def function(signature):
    start = MAIN.index(signature)
    return MAIN[start : MAIN.index("\n}\n", start)]


# One caller of startDeepSleep(), and it asks the one policy first.
calls = [
    path.name
    for path in (ROOT / "src").rglob("*.cpp")
    for line in path.read_text().splitlines()
    if re.search(r"\bstartDeepSleep\(", line.split("//")[0])
]
assert calls == ["main.cpp"], calls
in_order(
    function("static void sleepNow("),
    "clockSleep::plan(!bluetooth.running && !bluetooth.starting && !bluetooth.stopping);",
    "display.deepSleep();",
    "Storage.prepareForDeepSleep();",
    "HalPowerManager::prepareClockSleep(gpio, clock);",
    "powerManager.startDeepSleep(gpio, wakeOnHeldButton);",
)

# Normal sleep, the timer wake, a power press that was too short, and a start by USB power.
assert "  sleepNow(wakeOnHeldButton, /*panelAwake=*/false);" in function("void enterDeepSleep(")
assert len(re.findall(r"\bsleepNow\(", SETUP)) == 3
in_order(SETUP, "case HalGPIO::WakeupReason::PowerButton:", "sleepNow(/*wakeOnHeldButton=*/false, /*panelAwake=*/true);")
in_order(SETUP, "case HalGPIO::WakeupReason::AfterUSBPower:", "sleepNow(/*wakeOnHeldButton=*/false, /*panelAwake=*/true);")

# The latch is driven before its hold is released, the silent start is known before gpio.begin(), and a silent
# start (timer wake, or the restart after a crash in a silent wake) ends before anything else starts.
in_order(
    SETUP,
    "HalPowerManager::restoreLatch();",
    "BoardConfig::holdPowerRails();",
    "silentSync::begin(gpio.isTimerWake(), gpio.isCrashRestart());",
    "gpio.begin(wakeRoute::probesPanel(",
    "if (silentStart && !clockSleep::timerWakeBoots()) sleepNow(",
    "gpio.getWakeupReason()",
    "Storage.begin()",
    "SETTINGS.loadFromFile()",
)

# The clock policy reaches trustedtime before the clock chip can hide a lost clock; policy off keeps the old order.
in_order(
    SETUP,
    "const bool clockLost = clockPolicy::keepsClock() && trustedtime::init(true);",
    "trustedtime::adopt(",
    "if (!clockPolicy::keepsClock()) trustedtime::init();",
    "timeSource::begin(clockLost);",
    "if (clockPolicy::keepsClock()) clockLog::wake();",
)
# A card that cannot be read cuts the power in sleep, before anything else starts and before the file is read.
in_order(
    SETUP,
    "if (!Storage.begin()) {",
    "SETTINGS.keepClockInSleep = 0;",
    "setupDisplayAndFonts(",
    "return;",
    "SETTINGS.loadFromFile()",
)

# The test build flag is gone from code.
leftovers = [
    str(path.relative_to(ROOT))
    for pattern in ("src/**/*.h", "src/**/*.cpp", "platformio*.ini")
    for path in ROOT.glob(pattern)
    if "CROSSMX_KEEP_CLOCK_TEST" in path.read_text()
]
assert not leftovers, leftovers
print("sleep paths OK")
