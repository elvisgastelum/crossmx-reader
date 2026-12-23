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
in_order(
    prepare,
    "if (state_ == State::Question) {",
    "wakeSync::stayHere(result_.continuation);",
    "result_.continuation.kind = wakeSync::Continuation::Kind::NONE;",
    "splashRun::ended();",
)
# Any other way out, as the Home gesture, keeps an open question and removes the crash marker.
on_exit = SPLASH_CPP[SPLASH_CPP.index("void SyncSplashActivity::onExit()") :]
on_exit = on_exit[: on_exit.index("\n}\n")]
in_order(on_exit, "Kind::ASK) wakeSync::keepForLater(result_.continuation);", "splashRun::ended();", "Activity::onExit();")
answer = SPLASH_CPP[SPLASH_CPP.index("void SyncSplashActivity::answer(") :]
in_order(answer, "wakeSync::continueThere(", "result_.continuation.kind = wakeSync::Continuation::Kind::NONE;", "finish();")
question = SPLASH_CPP[SPLASH_CPP.index("splashSync::run(") :]
in_order(question, "ask();", "finish();")
assert "preventAutoSleep" not in SPLASH_H
# The question is drawn before it takes input, and a move is told also when a power press ended the sync.
in_order(question, "if (stopped) {", "page_.hold(result_.report);", "requestUpdateAndWait();", "enterPowerPress();", "ask();")
in_order(SPLASH_CPP, "renderer.displayBuffer(", "if (question_.isOpen()) question_.shown();", "question_.handleInput(")
in_order(question, "void SyncSplashActivity::ask() {", "question_.open(", "requestUpdateAndWait();")
# During the sync the page is drawn only when the model says so: when a step ended (test/reading_stats/wake_splash).
in_order(question, ".onStep =", "page_.stepChanged(", ")) return;", "self.requestUpdateAndWait();", "result_);")
for word in ("isReaderActivity", "emit", "drawPopup"):
    assert word not in SPLASH_CPP.replace("isReaderActivity() and", ""), word
    assert word not in SPLASH_H, word
leave = SPLASH_CPP[SPLASH_CPP.index("void SyncSplashActivity::leave()") :]
leave = leave[: leave.index("\n}\n")]
in_order(
    leave,
    "splashRun::ended();",
    "#if FREEINK_DEVICE_X4\n",
    "== splashSync::End::RESTART_KEEPING_SCREEN) {",
    "silentRestartKeepingScreen(toBook_);",
    "return;",
    "#endif",
    "activityManager.goHome();",
    # Without a restart, the same guard against a boot loop as a wake into the book in setup().
    "APP_STATE.openEpubPath.clear();",
    "APP_STATE.readerActivityLoadCount++;",
    "APP_STATE.saveToFile();",
    "activityManager.goToReader(",
)
assert len(re.findall(r"silentRestart\w*\(", SPLASH_CPP)) == 1
# Every board has the page: nothing but that restart asks for one.
assert SPLASH_CPP.count("FREEINK_DEVICE") == 1
assert "FREEINK_DEVICE" not in SPLASH_H

# Only main.cpp starts the page, and only the page draws itself.
users = sorted(
    path.name
    for path in (ROOT / "src").rglob("*")
    if path.suffix in (".cpp", ".h") and "startSyncSplash(" in path.read_text() and not path.name.startswith("SyncSplashActivity")
)
assert users == ["main.cpp"], users
drawers = sorted(
    path.name
    for path in (ROOT / "src").rglob("*")
    if path.suffix in (".cpp", ".h") and "drawSyncSplash(" in path.read_text()
)
assert drawers == ["SyncSplashActivity.cpp", "SyncSplashView.cpp", "SyncSplashView.h"], drawers

# The book sync at wake runs only from the page, and the page starts only when splashRun::start() says so: it says no
# with Automatic Sync off (test/reading_stats/wake_splash).
callers = sorted(
    path.name for path in (ROOT / "src").rglob("*.cpp") if re.search(r"\bsplashSync::run\(", path.read_text())
)
assert callers == ["SplashSync.cpp", "SyncSplashActivity.cpp"], callers  # the definition and its caller
in_order(
    SPLASH_CPP[SPLASH_CPP.index("bool startSyncSplash(") :],
    "if (!splashRun::start(userWake)) return false;\n",
    "makeUniqueNoThrow<SyncSplashActivity>(",
)

# A question kept by an earlier wake: the reader applies it before it reads the saved page, once per open, and loads the
# book after the answer. Sleep on it means "Stay" and the next wake opens the book again.
READER = (ROOT / "src/activities/reader/EpubReaderActivity.cpp").read_text()


def reader_function(signature):
    start = READER.index(signature)
    return READER[start : READER.index("\n}\n", start)]


assert READER.count("KeptQuestion::atOpen(") == 1
in_order(
    reader_function("bool EpubReaderActivity::loadBook() {"),
    "if (!keptChecked) {",
    "keptChecked = true;",
    "KeptQuestion::atOpen(renderer, bookPath);",
    "return false;",
    "loadedEpub->load(",
    "progress.bin",
    "goBack.open(bookPath);",
)
in_order(
    reader_function("void EpubReaderActivity::loopKeptQuestion() {"),
    "keptQuestion->box.handleInput(",
    "keptQuestion->answer(",
    "keptQuestion->box.close();",
    "loadBook();",
    "keptQuestion.reset();",
    "requestUpdate();",
    "handleLoadFailure()",
    "finish();",
)
in_order(
    reader_function("void EpubReaderActivity::render(RenderLock&& lock) {"),
    "if (keptQuestion) {",
    "ReaderUtils::displayWithRefreshCycle(",
    "keptQuestion->box.shown();",
    "return;",
    "ReaderActivity::render(",
)
in_order(
    reader_function("void EpubReaderActivity::prepareForSleep() {"),
    "APP_STATE.openEpubPath = bookPath;",
    "keptQuestion->answer(bookPath, /*continueThere=*/false);",
    "ReaderActivity::prepareForSleep();",
)
# Left at the question by Home or sleep, the book stays the last open one; the base class saves the state.
in_order(
    reader_function("void EpubReaderActivity::onExit() {"),
    "if (keptQuestion) APP_STATE.openEpubPath = bookPath;",
    "ReaderActivity::onExit();",
)

print("sleep paths OK")
