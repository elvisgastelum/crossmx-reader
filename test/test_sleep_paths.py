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

# The sync at sleep is one call of the shared process; the old dating and book calls stay for a flag-off build only.
assert "dateBeforeUpload" not in MAIN
sync_on_sleep = function("static void syncBookOnSleep(")
in_order(sync_on_sleep, "if (!allowNetwork) {", "sleepSync::run(", "#else", "joinWifiForSleep(false)", "syncOnSleep()", "#endif")
assert MAIN.count("sleepSync::run(") == 1 and MAIN.count("syncEngine::syncOnSleep()") == 1
in_order(function("void enterDeepSleep("), "activityManager.goToSleep(", "syncBookOnSleep(", "redrawAfterDating(")

# The latch is driven before its hold is released, the silent start is known before gpio.begin(), and a silent
# start (timer wake, or the restart after a crash in a silent wake) ends before anything else starts.
in_order(
    SETUP,
    "HalPowerManager::restoreLatch();",
    "BoardConfig::holdPowerRails();",
    "silentSync::begin(gpio.isTimerWake(), gpio.isCrashRestart());",
    "gpio.begin(wakeRoute::probesPanel(",
    "if (silentStart && !clockSleep::timerWakeBoots(renderer)) sleepNow(",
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

# The "Syncing device" page: its branch follows the four silent branches and comes before Home; a marker of a dead
# page is taken before the chain and keeps the crash screen away.
in_order(
    SETUP,
    "const bool splashDied = splashRun::takeMarker();",
    "} else if (rebootedFromPanic && !splashDied) {",
    "resume == BootResume::Silent && snapshotTarget == SILENT_REBOOT_TARGET_READER",
    "resume == BootResume::Silent && snapshotTarget == SILENT_REBOOT_TARGET_JOIN_NETWORK",
    "resume == BootResume::Silent && snapshotTarget == SILENT_REBOOT_TARGET_SETTINGS",
    "} else if (resume == BootResume::Silent) {",
    "} else if (!splashDied && readingstats::startSyncSplash(",
    "} else if (wakeToHome) {",
)
# Only a power-button wake may show it, so neither a timer wake nor a restart does. Main.cpp routes alike on every board.
assert "const bool isSleepWake = wakeupReason == HalGPIO::WakeupReason::PowerButton;" in SETUP
assert "startSyncSplash(renderer, mappedInputManager, isSleepWake, !wakeToHome)" in SETUP
assert "FREEINK_DEVICE" not in SETUP[SETUP.index("const bool wakeToHome =") : SETUP.index("} else if (wakeToHome) {")]
assert len(re.findall(r"resume == BootResume::Silent", SETUP[SETUP.index("takeMarker()") :])) >= 4

# The restart behind the page keeps the picture; the others still show the loading popup.
assert "drawPopup" not in function("void silentRestartKeepingScreen(")
assert "drawPopup" in function("static void silentRestartTo(")

# Sleeping from the page counts as a sleep from the reader when it opens a book; the flag is saved after the
# activities were told.
in_order(
    function("void enterDeepSleep("),
    "APP_STATE.lastSleepFromReader = activityManager.isReaderActivity();",
    "deliverSleepPluginEvents(",
    "APP_STATE.saveToFile();",
)
in_order(
    function("static void deliverSleepPluginEvents("),
    "activityManager.prepareForSleep()",
)
SPLASH_CPP = (ROOT / "src/readingstats/ui/SyncSplashActivity.cpp").read_text()
SPLASH_H = (ROOT / "src/readingstats/ui/SyncSplashActivity.h").read_text()
prepare = SPLASH_CPP[SPLASH_CPP.index("void SyncSplashActivity::prepareForSleep()") :]
prepare = prepare[: prepare.index("\n}\n")]
in_order(prepare, "APP_STATE.lastSleepFromReader = true;", "splashRun::ended();")
# No answer to the question of the page until the device sleeps means "Stay here".
in_order(prepare, "if (state_ == State::Question) wakeSync::stayHere(continuation_);", "splashRun::ended();")
question = SPLASH_CPP[SPLASH_CPP.index("wakeSync::run(") :]
in_order(question, "clockSyncRun::radioOff();", "ask();")
assert "preventAutoSleep" not in SPLASH_H
# The question is drawn before it takes input, and a move is told also when a power press ended the sync.
in_order(question, "showStatus(movedLine());", "enterPowerPress();", "if (!inputOpen_) {", "question_.handleInput(")
in_order(question, "void SyncSplashActivity::ask() {", "requestUpdateAndWait();", "lastHeld_ = millis();")
for word in ("isReaderActivity", "emit", "drawPopup"):
    assert word not in SPLASH_CPP.replace("isReaderActivity() and", ""), word
    assert word not in SPLASH_H, word
leave = SPLASH_CPP[SPLASH_CPP.index("void SyncSplashActivity::leave()") :]
leave = leave[: leave.index("\n}\n")]
in_order(leave, "splashRun::ended();", "silentRestartKeepingScreen(")

# Only main.cpp starts the page, and only the page and its style file draw the sync icon.
users = sorted(
    path.name
    for path in (ROOT / "src").rglob("*")
    if path.suffix in (".cpp", ".h") and "startSyncSplash(" in path.read_text() and not path.name.startswith("SyncSplashActivity")
)
assert users == ["main.cpp"], users
drawers = sorted(
    path.name
    for path in (ROOT / "src").rglob("*")
    if path.suffix in (".cpp", ".h") and "drawSyncSplashPage(" in path.read_text()
)
assert drawers == ["SleepStyleFull.cpp", "SleepStyleFull.h", "SyncSplashActivity.cpp"], drawers

# The book sync at wake runs only from the page, and the page starts only when splashRun::start() says so: it says no
# with Automatic Sync off (test/reading_stats/wake_splash).
callers = sorted(
    path.name for path in (ROOT / "src").rglob("*.cpp") if re.search(r"\bwakeSync::run\(", path.read_text())
)
assert callers == ["SyncSplashActivity.cpp"], callers
in_order(
    SPLASH_CPP[SPLASH_CPP.index("bool startSyncSplash(") :],
    "if (clockPolicy::board() != sleepPolicy::Board::X4) return false;\n",
    "if (!splashRun::start(userWake)) return false;\n",
    "makeUniqueNoThrow<SyncSplashActivity>(",
)

print("sleep paths OK")
