#include "Scenarios.h"

#include <Arduino.h>
#include <HalClock.h>
#include <HalGPIO.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Preferences.h>
#include <TrustedTime.h>
#include <XteinkDetect.h>
#include <esp_random.h>
#include <esp_sleep.h>

#include <cstdarg>
#include <cstdio>
#include <memory>

#include "Firmware.h"
#include "activities/reader/ReaderSession.h"
#include "readingstats/ClockDisplay.h"
#include "readingstats/LocalStats.h"
#include "readingstats/PageSidecar.h"
#include "readingstats/StatsCache.h"
#include "readingstats/dating/Dating.h"
#include "readingstats/dating/UploadDating.h"
#include "readingstats/held/HeldSessions.h"
#include "readingstats/session/SessionStamp.h"
#include "readingstats/time/DeviceTime.h"
#include "readingstats/time/ManualClock.h"
#include "readingstats/time/NetworkTime.h"
#include "readingstats/time/TimeSource.h"
#include "readingstats/time/TimeState.h"
#include "readingstats/ui/ClockSetModel.h"
#include "sync/ReadingSessionLog.h"

// After every other header: it defines time() as a macro.
#include <esp_sntp.h>

// Every case clears all fake state first, runs the code on the fake device and prints what it did. Nothing here
// reads the settings or the clock policy: with the setting off both trees take the same path.
//
// The count of SNTP restarts and starts is not recorded on purpose: the wait for network time now asks a second time
// after 2.5 s, for every setting.

namespace {
using std::string;

using heldSessions::Held;

std::vector<string> lines;

__attribute__((format(printf, 1, 2))) string fmt(const char* format, ...) {
  char buf[512];
  va_list args;
  va_start(args, format);
  vsnprintf(buf, sizeof(buf), format, args);
  va_end(args);
  return buf;
}

void add(const string& name, const string& result) { lines.push_back(name + " = " + result); }

long long num(const int64_t value) { return static_cast<long long>(value); }

// Text with the bytes a line cannot hold written as \xNN.
string esc(const string& text) {
  string out;
  for (const unsigned char c : text) {
    if (c == '\\' || c == '"') {
      out += '\\';
      out += static_cast<char>(c);
    } else if (c >= 0x20 && c < 0x7F) {
      out += static_cast<char>(c);
    } else if (c == '\n') {
      out += "\\n";
    } else {
      out += fmt("\\x%02X", c);
    }
  }
  return out;
}

string join(const std::vector<string>& parts, const char* separator) {
  string out;
  for (const string& part : parts) out += (out.empty() ? "" : separator) + part;
  return out;
}

// ---- names: an unknown value prints "?" ----

const char* name(const timeState::State value) {
  switch (value) {
    case timeState::State::Trusted:
      return "Trusted";
    case timeState::State::Estimated:
      return "Estimated";
    case timeState::State::NeverSynced:
      return "NeverSynced";
    default:
      return "?";
  }
}
const char* name(const manualClock::Set value) {
  switch (value) {
    case manualClock::Set::SET:
      return "SET";
    case manualClock::Set::REJECTED:
      return "REJECTED";
    case manualClock::Set::FAILED:
      return "FAILED";
    case manualClock::Set::HELD_FAILED:
      return "HELD_FAILED";
    default:
      return "?";
  }
}
const char* name(const manualClock::Outcome value) {
  switch (value) {
    case manualClock::Outcome::PENDING:
      return "PENDING";
    case manualClock::Outcome::ACCEPTED:
      return "ACCEPTED";
    case manualClock::Outcome::CORRECTED:
      return "CORRECTED";
    case manualClock::Outcome::UNCHECKED:
      return "UNCHECKED";
    default:
      return "?";
  }
}
const char* name(const sessionStamp::Disposition value) {
  switch (value) {
    case sessionStamp::Disposition::APPEND:
      return "APPEND";
    case sessionStamp::Disposition::HELD:
      return "HELD";
    case sessionStamp::Disposition::DROPPED:
      return "DROPPED";
    default:
      return "?";
  }
}
const char* name(const dating::Prepared value) {
  switch (value) {
    case dating::Prepared::NOTHING_HELD:
      return "NOTHING_HELD";
    case dating::Prepared::DATED:
      return "DATED";
    case dating::Prepared::TIMED_OUT:
      return "TIMED_OUT";
    default:
      return "?";
  }
}
const char* name(const dating::Notice value) {
  switch (value) {
    case dating::Notice::GETTING_TIME:
      return "GETTING_TIME";
    case dating::Notice::TIMED_OUT:
      return "TIMED_OUT";
    case dating::Notice::READY:
      return "READY";
    default:
      return "?";
  }
}
const char* name(const HalGPIO::WakeupReason value) {
  switch (value) {
    case HalGPIO::WakeupReason::PowerButton:
      return "PowerButton";
    case HalGPIO::WakeupReason::AfterFlash:
      return "AfterFlash";
    case HalGPIO::WakeupReason::AfterUSBPower:
      return "AfterUSBPower";
    case HalGPIO::WakeupReason::Other:
      return "Other";
    default:
      return "?";
  }
}
const char* name(const clockSet::SetNote value) {
  switch (value) {
    case clockSet::SetNote::NONE:
      return "NONE";
    case clockSet::SetNote::SET:
      return "SET";
    case clockSet::SetNote::DATED:
      return "DATED";
    case clockSet::SetNote::REJECTED:
      return "REJECTED";
    case clockSet::SetNote::FAILED:
      return "FAILED";
    case clockSet::SetNote::HELD_FAILED:
      return "HELD_FAILED";
    default:
      return "?";
  }
}
const char* name(const clockSet::CheckNote value) {
  switch (value) {
    case clockSet::CheckNote::NONE:
      return "NONE";
    case clockSet::CheckNote::ACCEPTED:
      return "ACCEPTED";
    case clockSet::CheckNote::CORRECTED:
      return "CORRECTED";
    default:
      return "?";
  }
}

// ---- the world ----

constexpr int64_t HOUR = 3600;
constexpr int64_t LOCAL_MIDNIGHT = 1799992800;  // 2027-01-15 00:00 in the zone set below
constexpr int64_t AT = LOCAL_MIDNIGHT + 12 * HOUR;
constexpr int64_t CHIP_UNSET = 946684800;  // an unset chip answers 2000-01-01
constexpr int64_t MANUAL_UTC = AT + 1000;
constexpr int64_t DELTA = 4000;  // how far the clock was off at the first sync of a story
const string DOC = "0123456789abcdef0123456789abcdef";
const string TITLE = "A Book";
const string BOOK = "/books/a.epub";

enum class Chip { None, Good, Unset };
const Chip CHIPS[] = {Chip::None, Chip::Good, Chip::Unset};
const char* const CHIP_NAMES[] = {"nochip", "chip", "unsetchip"};

// How the clock came by its time.
enum class Sit { Never, Floor, Synced, Synced30h, Manual, ManualSynced };
const Sit SITS[] = {Sit::Never, Sit::Floor, Sit::Synced, Sit::Synced30h, Sit::Manual, Sit::ManualSynced};
const char* const SIT_NAMES[] = {"never", "floor", "synced", "synced30h", "manual", "manualsynced"};

void setChip(const Chip chip, const int64_t at) {
  fake::chipPresent = chip != Chip::None;
  fake::chipNow = chip == Chip::Good ? at : chip == Chip::Unset ? CHIP_UNSET : 0;
}

// The clock moves; the saved floor follows it unless there is none.
void tick(const int64_t raw) {
  fake::rawTime = raw;
  if (fake::now != 0) fake::now = raw;
}

// An SNTP step, as the sntp_sync_time() override does it.
void step(const int64_t before, const int64_t after) {
  timeSource::beginStep();
  fake::rawTime = after;
  fake::now = after;
  timeSource::recordStep(before, after);
}

void powerLoss() {
  firmware::clearRtc();
  timeSource::begin();
}

// All fake state, and a power-on of the clock code.
void reset() {
  fake::reset();
  fake::resetCut();
  fake::opened.clear();
  fake::mounts = 0;
  fake::chipNow = 0;
  fake::chipPresent = false;
  fake::chipDisplayCalls = 0;
  fake::onChipRead = nullptr;
  fake::now = 0;
  fake::rawTime = 400;
  fake::syncResult = true;
  fake::syncCalls = 0;
  fake::noteCalls = 0;
  fake::startSyncCalls = 0;
  fake_nvs::storedFloor = 0;
  fake_nvs::storedSpan = 0;
  fake_nvs::opens = true;
  fake_nvs::writes = true;
  fake_nvs::clearKeyed();
  fake_random::next = 0xABCD1234;
  fake_hw::ops.clear();
  fake_hw::usb = false;
  fake_hw::powerPressed = false;
  fake_hw::powerReleasedAtMs = ~0UL;
  fake_hw::nowMs = 0;
  fake_hw::deviceOverride = 1;
  fake_hw::verdict = 0;
  fake_hw::resetReason = ESP_RST_POWERON;
  fake_hw::wakeupCause = ESP_SLEEP_WAKEUP_UNDEFINED;
  fake_adc::feed({});
  fake_arduino::onDelay = nullptr;
  fake_sntp::status = SNTP_SYNC_STATUS_RESET;
  fake_sntp::completeAt = ~0UL;
  fake_sntp::enabled = true;
  fake_clock::now = -1;
  gpio = HalGPIO();
  manualClock::detail::reset();
  dating::detail::resetBackground();
  firmware::clearRtc();
  firmware::published.clear();
  firmware::bootClock();
  setenv("TZ", "CST6CDT,M3.2.0,M11.1.0", 1);
  tzset();
  I18N.setLanguage(Language::EN);
}

// The clock as it is when `at` is the time of day on the wall: `sit` is how it came by its time.
void arrange(const Sit sit, const Chip chip, const int64_t at) {
  reset();
  setChip(chip, at);
  switch (sit) {
    case Sit::Never:
      break;  // time() counts from near 0
    case Sit::Floor:
      fake::now = at - 100;
      fake::rawTime = at;
      break;
    case Sit::Synced:
      step(at - 7, at);
      break;
    case Sit::Synced30h:
      step(at - 30 * HOUR - 7, at - 30 * HOUR);
      tick(at);
      break;
    case Sit::Manual:
    case Sit::ManualSynced:
      fake::now = at - 2 * HOUR - 100;
      fake::rawTime = at - 2 * HOUR;
      manualClock::set(at);
      if (sit == Sit::ManualSynced) step(at - 2 * HOUR, at);
      break;
  }
}

// What is in the fake storage: the session log, the held file, and every file with its size.
string storage() {
  string files;
  for (const auto& entry : fake::files) {
    files += entry.first + (entry.second->directory ? "/" : ":" + std::to_string(entry.second->bytes.size())) + ",";
  }
  return "log=\"" + esc(fake::contents("/.crosspoint/reading_sessions.jsonl")) + "\" held=\"" +
         esc(fake::contents(heldSessions::PATH)) + "\" files=" + files;
}

// ---- sleep and wake ----

struct Board {
  const char* name;
  uint8_t override;
  int verdict;  // used when override is 0: 0 unclear, 1 X4, 2 X3
};
const Board BOARDS[] = {{"x4", 1, 0}, {"x3", 2, 0}, {"unclear", 0, 0}, {"probex4", 0, 1}, {"probex3", 0, 2}};

string ops() { return join(fake_hw::ops, ","); }

string facts() {
  return fmt("reads=%d notes=%d mounts=%d files=%zu", fake_adc::reads, fake::noteCalls, fake::mounts,
             fake::files.size());
}

// What setup() does with the hardware at a start; "SLEPT" when it sleeps again.
string start(const Board& board, const int resetReason, const int cause, const bool usb) {
  reset();
  fake_hw::deviceOverride = board.override;
  fake_hw::verdict = board.verdict;
  fake_hw::usb = usb;
  fake_hw::resetReason = resetReason;
  fake_hw::wakeupCause = cause;
  try {
    firmware::start();
  } catch (const Asleep&) {
    return "SLEPT";
  }
  return "";
}

void sleepScenarios() {
  const uint32_t batteries[] = {1760, 1910};  // 3% and 50%
  for (const Board& board : BOARDS) {
    for (const bool held : {false, true}) {
      for (const bool usb : {false, true}) {
        for (const uint32_t millivolts : batteries) {
          for (const bool panelAwake : {false, true}) {
            start(board, ESP_RST_POWERON, ESP_SLEEP_WAKEUP_UNDEFINED, usb);
            fake_hw::ops.clear();
            fake_adc::feed({millivolts});
            bool slept = false;
            try {
              firmware::sleep(held, panelAwake);
            } catch (const Asleep&) {
              slept = true;
            }
            add(fmt("sleep.%s.held%d.usb%d.mv%u.panel%d", board.name, held, usb, millivolts, panelAwake),
                fmt("slept=%d ops=", slept) + ops() + " " + facts());
          }
        }
      }
    }
  }
}

void wakeScenarios() {
  struct Cause {
    const char* name;
    int reset;
    int cause;
  };
  const Cause causes[] = {{"poweron", ESP_RST_POWERON, ESP_SLEEP_WAKEUP_UNDEFINED},
                          {"software", ESP_RST_SW, ESP_SLEEP_WAKEUP_UNDEFINED},
                          {"gpio", ESP_RST_DEEPSLEEP, ESP_SLEEP_WAKEUP_GPIO},
                          {"ext1", ESP_RST_DEEPSLEEP, ESP_SLEEP_WAKEUP_EXT1},
                          {"panic", ESP_RST_PANIC, ESP_SLEEP_WAKEUP_UNDEFINED}};
  constexpr unsigned long WAKE_HOLD_MS = 400;  // PowerButtonInput::LONG_PRESS_MS
  for (const Board& board : {BOARDS[0], BOARDS[1], BOARDS[2]}) {
    for (const Cause& cause : causes) {
      for (const bool usb : {false, true}) {
        const string slept = start(board, cause.reset, cause.cause, usb);
        const string started = ops() + " " + facts();
        fake_hw::ops.clear();
        const HalGPIO::WakeupReason reason = gpio.getWakeupReason();
        add(fmt("wake.%s.%s.usb%d", board.name, cause.name, usb),
            fmt("slept=%d ", !slept.empty()) + "ops=" + started +
                fmt(" reason=%s usb=%d later=", name(reason), gpio.isUsbConnected()) + ops());
      }
    }
    // A press that lasts, and one that ends early.
    for (const unsigned long releasedAfter : {0UL, 1UL, 100UL, 399UL, 400UL, 5000UL}) {
      start(board, ESP_RST_DEEPSLEEP, ESP_SLEEP_WAKEUP_GPIO, false);
      fake_hw::ops.clear();
      const unsigned long began = fake_hw::nowMs;
      fake_hw::powerPressed = true;
      fake_hw::powerReleasedAtMs = releasedAfter == 5000 ? ~0UL : began + releasedAfter;
      const bool held = gpio.verifyPowerButtonWakeup(WAKE_HOLD_MS);
      add(fmt("wake.%s.press%lu", board.name, releasedAfter),
          fmt("held=%d waited=%lu ops=", held, fake_hw::nowMs - began) + ops());
    }
  }
}

// ---- the clock text ----

string hourText(const bool use12Hour, const size_t size) {
  char buf[40] = {};
  return clockDisplay::formatTime(buf, size, use12Hour) ? "'" + string(buf) + "'" : "-";
}

string headerDates() {
  string out;
  tm local{};
  const bool hasDate = clockDisplay::localTime(local);
  for (const Language language : {Language::EN, Language::ES}) {
    I18N.setLanguage(language);
    char buf[64] = {};
    out += " date" + string(language == Language::EN ? "En" : "Es") + "=" +
           (hasDate && firmware::headerDate(buf, sizeof(buf), local) ? "'" + string(buf) + "'" : "-");
  }
  I18N.setLanguage(Language::EN);
  return out;
}

string syncRows() {
  string out;
  for (const bool use12Hour : {false, true}) {
    for (const bool chipSynced : {false, true}) {
      char buf[40] = {};
      out += fmt(" row%d%d=", use12Hour, chipSynced) +
             (clockSet::syncRowTime(buf, sizeof(buf), use12Hour, chipSynced) ? "'" + string(buf) + "'" : "-");
    }
  }
  return out;
}

string manualState() {
  int64_t now = 0;
  int64_t offset = 0;
  uint32_t generation = 0;
  manualClock::CheckResult check{};
  const bool hasNow = manualClock::now(now);
  const bool hasOffset = manualClock::rawOffset(offset, generation);
  const bool hasCheck = manualClock::lastCheck(check);
  return fmt("manualNow=%lld offset=%lld/%u pending=%d chipOver=%d chipSync=%d chipWrite=%d", hasNow ? num(now) : -1LL,
             hasOffset ? num(offset) : -1LL, hasOffset ? generation : 0u, manualClock::checkPending(),
             manualClock::chipOverridden(), manualClock::chipSyncAllowed(), manualClock::chipWriteDue()) +
         (hasCheck ? fmt(" check=%s/%u/%lld/%lld", name(check.outcome), check.offsetGeneration, num(check.diff),
                         num(check.at))
                   : " check=none");
}

string clockResult() {
  const timeState::Info info = timeState::now();
  int64_t date = 0;
  const bool hasDate = timeState::dateEpoch(date);
  int64_t chip = 0;
  string out =
      fmt("state=%s known=%lld manual=%d raw=%lld date=%lld chipEpoch=%d chipDate=%d shown=%d dateShown=%d",
          name(info.state), num(info.knownNow), info.manual, num(timeState::rawTime()), hasDate ? num(date) : -1LL,
          timeState::chipEpoch(chip), timeState::chipDate(chip), clockDisplay::shown(), clockDisplay::dateShown());
  out += " t24=" + hourText(false, 40) + " t12=" + hourText(true, 40) + headerDates() + syncRows();
  return out + " " + manualState();
}

void clockScenarios() {
  const struct {
    int hour, minute;
  } times[] = {{0, 5}, {12, 0}, {13, 0}, {23, 59}};
  for (const Sit sit : SITS) {
    for (const Chip chip : CHIPS) {
      const string base = fmt("clock.%s.%s", SIT_NAMES[static_cast<int>(sit)], CHIP_NAMES[static_cast<int>(chip)]);
      for (const auto& time : times) {
        arrange(sit, chip, LOCAL_MIDNIGHT + time.hour * HOUR + time.minute * 60);
        add(fmt("%s.h%02d%02d", base.c_str(), time.hour, time.minute), clockResult());
      }
      arrange(sit, chip, LOCAL_MIDNIGHT + 13 * HOUR);
      string sizes;
      for (const bool use12Hour : {false, true}) {
        for (const size_t size : {0u, 1u, 5u, 6u, 8u, 9u, 10u}) {
          sizes += fmt(" %s%zu=", use12Hour ? "b12_" : "b24_", size) + hourText(use12Hour, size);
        }
      }
      add(base + ".sizes", sizes);
    }
  }
}

// ---- the manual clock ----

void manualScenarios() {
  for (const Chip chip : {Chip::None, Chip::Good}) {
    const string c = CHIP_NAMES[static_cast<int>(chip)];
    arrange(Sit::Floor, chip, AT);
    const manualClock::Set answer = manualClock::set(MANUAL_UTC);
    add("manual.set.before_sync." + c, string(name(answer)) + " " + manualState() + " " + storage());

    for (const Sit sit : {Sit::Synced, Sit::Synced30h}) {
      arrange(sit, chip, AT);
      add(fmt("manual.set.after_%s.%s", SIT_NAMES[static_cast<int>(sit)], c.c_str()),
          string(name(manualClock::set(AT + 100))) + " " + manualState());
    }
    for (const int64_t utc : {0LL, -1LL, 946684800LL, 1735689599LL, 1735689600LL, 4102444799LL, 4102444800LL}) {
      arrange(Sit::Floor, chip, AT);
      add(fmt("manual.set.utc%lld.%s", num(utc), c.c_str()), string(name(manualClock::set(utc))) + " " + manualState());
    }

    // A step after the setting checks it.
    for (const int64_t diff : {0LL, 599LL, 600LL, 601LL, -600LL, -601LL, -3600LL}) {
      arrange(Sit::Floor, chip, AT);
      const manualClock::Set answer2 = manualClock::set(MANUAL_UTC);
      int64_t offset = 0;
      uint32_t generation = 0;
      manualClock::rawOffset(offset, generation);
      tick(AT + 5);
      step(AT + 5, AT + 5 + offset + diff);
      manualClock::poll();
      string out = string(name(answer2)) + " afterStep: " + clockResult();
      manualClock::Due due{};
      const bool isDue = manualClock::checkDue(due);
      out += isDue ? fmt(" due=%s/%u/%lld/%lld", name(due.outcome), due.offsetGeneration, num(due.diff),
                         num(due.networkNow))
                   : " due=none";
      if (isDue) manualClock::finishCheck(due);
      out += " finished: " + manualState();
      manualClock::CheckResult check{};
      const bool hasCheck = manualClock::lastCheck(check);
      const clockSet::CheckInfo info = clockSet::checkNote(hasCheck, check);
      char note[300] = {};
      clockSet::formatNote(note, sizeof(note), clockSet::applied(answer2, 0), hasCheck, check);
      out += fmt(" note=%s/%u/%u '%s'", name(info.note), info.hours, info.minutes, note);
      add(fmt("manual.check.diff%lld.%s", num(diff), c.c_str()), out);
    }
  }

  // The notes the Clock screen shows for each answer.
  for (const manualClock::Set outcome :
       {manualClock::Set::SET, manualClock::Set::REJECTED, manualClock::Set::FAILED, manualClock::Set::HELD_FAILED}) {
    for (const size_t held : {0u, 1u, 7u}) {
      reset();
      const clockSet::Applied applied = clockSet::applied(outcome, held);
      char note[300] = {};
      clockSet::formatNote(note, sizeof(note), applied, false, manualClock::CheckResult{});
      add(fmt("manual.note.%s.held%zu", name(outcome), held),
          fmt("%s/%u '%s'", name(applied.note), applied.dated, note));
    }
  }
}

// ---- sessions ----

void stampRender(ReaderSession& session, const uint32_t millisNow) {
  const sessionStamp::Stamp stamp = sessionStamp::take();
  session.setNextTag(stamp.tag);
  session.onRenderComplete(millisNow, stamp.epoch, stamp.fromChip, 1000);
}

// A reading session the way the reader sees it: a stamp at every render, a forward turn, `seconds` on. `between`
// runs after the first render, for a clock that moves while the book is open.
ReaderSession readFor(const int64_t startRaw, const uint32_t seconds = 12, void (*between)() = nullptr) {
  ReaderSession session;
  tick(startRaw);
  stampRender(session, 0);
  session.noteTurn(true, true);
  if (between) between();
  tick(startRaw + seconds);
  stampRender(session, seconds * 1000);
  return session;
}

// What ReaderActivity::flushReaderSession() does with the session.
string flush(const ReaderSession& session) {
  if (!session.isEmitWorthy()) return "skipped";
  sessionStamp::Facts facts;
  facts.start = session.startTime();
  facts.fromChip = session.startFromChip();
  facts.tag = session.startTag();
  facts.seconds = session.durationSeconds();
  facts.pages = session.forwardPages();
  facts.startBp = session.startProgressBp();
  facts.endBp = session.endProgressBp();
  facts.logDocument = &DOC;
  facts.pluginDocument = &DOC;
  facts.title = &TITLE;
  facts.path = &BOOK;
  const sessionStamp::Disposition disposition = sessionStamp::flushSession(facts);
  if (disposition == sessionStamp::Disposition::APPEND) {
    PageSidecar::append(session.startTime(), session.forwardPages());
    readingSessionLog::append(DOC, BOOK, TITLE, session.startTime(), session.startFromChip(), session.durationSeconds(),
                              session.startProgressBp(), session.endProgressBp());
  }
  return name(disposition);
}

string stampText() {
  const sessionStamp::Stamp stamp = sessionStamp::take();
  return fmt("epoch=%lld chip=%d span=%u gen=%u trusted=%d", num(stamp.epoch), stamp.fromChip, stamp.tag.span,
             stamp.tag.generation, stamp.tag.trusted);
}

// The starts that dating announced so far.
string datedText() {
  std::vector<string> starts;
  for (const int64_t start : firmware::published) starts.push_back(std::to_string(start));
  return "dated=[" + join(starts, ",") + "]";
}

string resultText(const dating::Result& result) {
  return fmt("published=%u announced=%u held=%zu ok=%d waiting=%d more=%d ", result.published, result.announced,
             result.held, result.ok, result.waiting, result.more) +
         datedText();
}

string batchTime() {
  int64_t out = -1;
  const bool ok = deviceTime::forSystemClockBatch(out);
  return fmt("batch=%d/%lld", ok, num(out));
}

// The figures the stats screens show: the cache is brought up to date from the session log first, as they do.
string statsText() {
  const StatsCache::UpdateResult updated = StatsCache::update();
  auto summary = std::make_unique<StatsCache::Summary>();
  const bool ok = localStats::load(*summary);
  const StatsMath::Totals totals = summary->totals();
  const localStats::Today today = localStats::today();
  return fmt("update=%d load=%d sessions=%u seconds=%llu longest=%u pages=%u undated=%u days=%u first=%d today=%d/%s",
             static_cast<int>(updated), ok, totals.sessions, static_cast<unsigned long long>(totals.seconds),
             totals.longestSessionSeconds, totals.pages, totals.undatedSessions, totals.readingDays, totals.firstDay,
             today.day, name(today.state));
}

void sessionScenarios() {
  for (const Sit sit : SITS) {
    for (const Chip chip : CHIPS) {
      const string base = fmt("sessions.%s.%s", SIT_NAMES[static_cast<int>(sit)], CHIP_NAMES[static_cast<int>(chip)]);
      arrange(sit, chip, AT);
      add(base + ".stamp", stampText() + " " + batchTime());
      const ReaderSession session = readFor(fake::rawTime + 60);
      add(base + ".flush", flush(session) + " " + storage());
      add(base + ".stats", statsText());
      add(base + ".dating",
          resultText(dating::dateAndPublish()) + " " + batchTime() + " " + statsText() + " " + storage());
    }
  }
}

// One story each; every one ends with what was dated, the stats and the storage.
void story(const string& name_, const dating::Result& result) {
  add("sessions." + name_, resultText(result) + " " + statsText() + " " + batchTime() + " " + storage());
}

void stepNow() { step(fake::rawTime + 5, fake::rawTime + 5 + DELTA); }

void sessionStories() {
  // A session that starts before a step and ends after it.
  arrange(Sit::Floor, Chip::None, AT);
  add("sessions.across_step.flush", flush(readFor(AT, 30, stepNow)));
  story("across_step", dating::dateAndPublish());

  // Held sessions of three power-ons, dated by one sync.
  arrange(Sit::Floor, Chip::None, AT);
  std::vector<string> flushes;
  for (int powerOn = 0; powerOn < 3; ++powerOn) {
    if (powerOn > 0) {
      powerLoss();
      tick(AT + powerOn * 86400);
    }
    flushes.push_back(flush(readFor(fake::rawTime + 100)));
    flushes.push_back(flush(readFor(fake::rawTime + 100, 40)));
  }
  add("sessions.three_power_ons.flush", join(flushes, ",") + " " + statsText());
  tick(fake::rawTime + 100);
  step(fake::rawTime, fake::rawTime + DELTA);
  story("three_power_ons", dating::dateAndPublish());

  // A second sync in the same power-on, after the clock drifted.
  arrange(Sit::Synced, Chip::None, AT);
  flushes.clear();
  flushes.push_back(flush(readFor(AT + 60)));
  tick(AT + 31 * HOUR);
  flushes.push_back(flush(readFor(AT + 31 * HOUR)));
  add("sessions.second_sync.before", join(flushes, ",") + " " + stampText() + " " + batchTime() + " " + statsText());
  tick(AT + 31 * HOUR + 100);
  step(AT + 31 * HOUR + 100, AT + 31 * HOUR + 10);  // the clock ran 90 s fast
  add("sessions.second_sync.after", stampText() + " " + batchTime() + " " + clockResult());
  flushes.clear();
  flushes.push_back(flush(readFor(AT + 31 * HOUR + 100)));
  flushes.push_back(flush(readFor(AT + 31 * HOUR + 200, 30, [] { step(fake::rawTime + 5, fake::rawTime + 5 - 20); })));
  add("sessions.second_sync.flush", join(flushes, ","));
  story("second_sync", dating::dateAndPublish());

  // Manual starts, then a sync.
  arrange(Sit::Floor, Chip::None, AT);
  std::vector<string> manual;
  manual.push_back(flush(readFor(AT + 10)));
  manual.push_back(name(manualClock::set(MANUAL_UTC)));
  manual.push_back(flush(readFor(AT + 100)));
  manual.push_back(flush(readFor(AT + 200)));
  add("sessions.manual_then_sync.flush", join(manual, ",") + " " + statsText() + " " + manualState());
  tick(AT + 300);
  int64_t offset = 0;
  uint32_t generation = 0;
  manualClock::rawOffset(offset, generation);
  step(AT + 300, AT + 300 + offset + 25);
  add("sessions.manual_then_sync.step", clockResult());
  story("manual_then_sync", dating::dateAndPublish());
  add("sessions.manual_then_sync.check", manualState());
}

// ---- dating in the background and before an upload ----

Held makeHeld(const int64_t raw, const uint32_t span, const uint32_t generation = 0) {
  Held held;
  held.rawStart = raw;
  held.span = span;
  held.generation = generation;
  held.rawEnd = raw + 60;
  held.seconds = 60;
  held.pages = 5;
  held.startBp = 10;
  held.endBp = 20;
  char hex[33];
  snprintf(hex, sizeof(hex), "%016llx%016llx", static_cast<unsigned long long>(span),
           static_cast<unsigned long long>(raw));
  heldSessions::docFromHex(hex, held.logDoc);
  snprintf(held.title, sizeof(held.title), "Book");
  snprintf(held.path, sizeof(held.path), "/books/a.epub");
  return held;
}

void hold(const size_t count, const int64_t firstRaw) {
  const uint32_t span = timeSource::snapshot().span;
  for (size_t i = 0; i < count; ++i) heldSessions::append(makeHeld(firstRaw + static_cast<int64_t>(i) * 100, span));
}

void backgroundScenarios() {
  for (const size_t count : {3u, 40u}) {
    arrange(Sit::Floor, Chip::None, AT);
    hold(count, AT);
    std::vector<string> loops;
    uint32_t nowMs = 1000;
    for (int loop = 0; loop < 8; ++loop) {
      if (loop == 1) step(fake::rawTime + 5, fake::rawTime + 5 + DELTA);
      if (loop == 5) dating::requestBackground();
      loops.push_back(fmt("%u:%u/%zu", nowMs, dating::pollBackground(nowMs), heldSessions::count()));
      nowMs += loop < 3 ? 100 : 40000;
    }
    add(fmt("dating.poll.held%zu", count), join(loops, " ") + " " + datedText() + " " + storage());
  }
}

std::vector<string> notices;
void onNotice(void*, const dating::Notice notice) { notices.push_back(name(notice)); }

// The SNTP task answers this many ms after the test arms it; never when it is 0.
unsigned long answerAt = 0;
unsigned long armedAt = 0;
void sntpTask(const unsigned long ticks) {
  if (answerAt != 0 && ticks - armedAt >= answerAt && !timeSource::snapshot().hasStep) {
    step(fake::rawTime + 1, fake::rawTime + 1 + DELTA);
  }
}

void uploadScenarios() {
  struct Case {
    const char* name;
    Sit sit;
    size_t held;
    unsigned long answerAfter;
  };
  const Case cases[] = {{"arrives", Sit::Floor, 2, 3000},
                        {"arrives_late", Sit::Floor, 2, 9900},
                        {"times_out", Sit::Floor, 2, 0},
                        {"nothing_held", Sit::Floor, 0, 3000},
                        {"synced", Sit::Synced, 2, 0},
                        {"synced30h", Sit::Synced30h, 2, 0},
                        {"manual", Sit::Manual, 2, 3000},
                        {"never_arrives", Sit::Never, 2, 0},
                        {"never_arrives_later", Sit::Never, 2, 4000}};
  for (const Case& c : cases) {
    arrange(c.sit, Chip::None, AT);
    hold(c.held, AT - 1000);
    notices.clear();
    answerAt = c.answerAfter;
    armedAt = fake_arduino::ticks;
    fake_arduino::onDelay = sntpTask;
    const unsigned long began = fake_arduino::ticks;
    const bool needed = networkTime::needed();
    const dating::Upload upload = dating::dateBeforeUpload(onNotice, nullptr);
    add(fmt("upload.%s", c.name),
        fmt("needed=%d prepared=%s waited=%d notices=", needed, name(upload.prepared), upload.waited) +
            join(notices, ",") + fmt(" elapsed=%lu ", fake_arduino::ticks - began) + resultText(upload.result) + " " +
            batchTime() + " " + storage());
  }
}

}  // namespace

void policyOffReset() { reset(); }

std::vector<string> policyOffScenarios() {
  lines.clear();
  sleepScenarios();
  wakeScenarios();
  clockScenarios();
  manualScenarios();
  sessionScenarios();
  sessionStories();
  backgroundScenarios();
  uploadScenarios();
  return lines;
}
