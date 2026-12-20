#if CROSSMX_READING_STATS

#include "SessionLogReader.h"

#include <ArduinoJson.h>
#include <Memory.h>
#include <Utf8.h>

#include <algorithm>
#include <cstring>

namespace {
constexpr int MAX_PROGRESS_BP = 10000;

bool isHex32(const char* text) {
  return strlen(text) == SessionLogReader::DOC_ID_LENGTH &&
         strspn(text, "0123456789abcdefABCDEF") == SessionLogReader::DOC_ID_LENGTH;
}

// A missing key reads as 0; a present one must be an integer in 0..10000.
bool readProgress(JsonVariantConst value, uint16_t& out) {
  out = 0;
  if (value.isNull()) return true;
  if (!value.is<int>()) return false;
  const int bp = value.as<int>();
  if (bp < 0 || bp > MAX_PROGRESS_BP) return false;
  out = static_cast<uint16_t>(bp);
  return true;
}

bool parseSession(const char* line, SessionLogReader::Session& out) {
  if (line[0] == '\0') return false;
  JsonDocument doc;
  if (deserializeJson(doc, line, strlen(line), DeserializationOption::NestingLimit(4))) return false;
  if (!doc.is<JsonObjectConst>()) return false;

  if (!doc["doc"].is<const char*>()) return false;
  const char* document = doc["doc"].as<const char*>();
  if (!isHex32(document)) return false;
  if (!doc["start"].is<int64_t>() || !doc["secs"].is<uint32_t>()) return false;

  SessionLogReader::Session session{};
  if (!readProgress(doc["from"], session.fromBp) || !readProgress(doc["to"], session.toBp)) return false;

  memcpy(session.doc, document, SessionLogReader::DOC_ID_LENGTH);
  session.doc[SessionLogReader::DOC_ID_LENGTH] = '\0';
  session.start = doc["start"].as<int64_t>();
  session.seconds = doc["secs"].as<uint32_t>();
  session.utcOffsetMinutes = static_cast<int16_t>(std::clamp(doc["tz"] | 0, -720, 840));
  session.fromChip = (doc["clk"] | 0) == 1;

  const char* title = doc["title"] | "";
  const int titleLength = static_cast<int>(std::min(strlen(title), SessionLogReader::MAX_TITLE_BYTES));
  const int kept = utf8SafeTruncateBuffer(title, titleLength);
  memcpy(session.title, title, kept);
  session.title[kept] = '\0';

  out = session;
  return true;
}
}  // namespace

bool SessionLogReader::open(const size_t offset) {
  close();
  skipped_ = 0;
  restarted_ = false;
  failed_ = false;
  size_ = 0;
  offset_ = 0;
  line_ = makeUniqueNoThrow<char[]>(MAX_LINE + 1);
  if (!line_) return false;

  if (!Storage.exists(LOG_PATH)) {
    restarted_ = offset > 0;
    return true;
  }
  file_ = Storage.open(LOG_PATH);
  if (!file_) {
    line_.reset();
    return false;
  }
  size_ = file_.size();
  // A log that shrank was replaced; start over.
  if (offset > size_) {
    offset_ = 0;
    restarted_ = true;
  } else {
    offset_ = offset;
  }
  return true;
}

void SessionLogReader::close() {
  // HalFile::close asserts on a file that was never opened.
  if (file_) file_.close();
  line_.reset();
}

// Same scan as readLine in src/sync/ReadingSessionLog.cpp: a line of MAX_LINE bytes or more
// comes back empty. Returns false, leaving offset_ alone, when no complete line is left.
bool SessionLogReader::readLine() {
  if (!line_ || !file_) return false;
  char* const line = line_.get();
  size_t next = offset_;
  bool overlong = false;
  while (file_.seek(next)) {
    const int got = file_.read(line, MAX_LINE);
    if (got < 0) failed_ = true;
    if (got <= 0) return false;
    if (const void* newline = memchr(line, '\n', got)) {
      const size_t length = static_cast<const char*>(newline) - line;
      line[overlong ? 0 : length] = '\0';
      offset_ = next + length + 1;
      return true;
    }
    if (static_cast<size_t>(got) < MAX_LINE) return false;
    overlong = true;
    next += got;
  }
  failed_ = true;
  return false;
}

bool SessionLogReader::next(Session& out) {
  while (readLine()) {
    if (parseSession(line_.get(), out)) return true;
    ++skipped_;
  }
  return false;
}

#endif
