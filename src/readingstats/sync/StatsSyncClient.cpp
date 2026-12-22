#if CROSSMX_READING_STATS

#include "StatsSyncClient.h"

#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <Logging.h>

#include "sync/SyncRequest.h"

namespace {
constexpr size_t MAX_ACCOUNT = 512;
// A counters PUT answer is {"until": n, "counter_ids": 1}; nothing else is kept.
constexpr size_t ACK_MAX_BODY = 1024;
constexpr uint8_t ACK_NESTING = 2;

uint8_t markBit(const StatsSyncClient::Endpoint endpoint) {
  return static_cast<uint8_t>(1u << static_cast<uint8_t>(endpoint));
}
}  // namespace

uint8_t StatsSyncClient::Unsupported::load() {
  if (!Storage.exists(PATH)) return 0;
  HalFile file = Storage.open(PATH);
  if (!file) return 0;
  uint8_t header[4] = {};
  const std::string account = SyncRequest::account();
  uint8_t mask = 0;
  if (file.read(header, sizeof(header)) == sizeof(header) && header[0] == VERSION) {
    const size_t length = header[2] | (static_cast<size_t>(header[3]) << 8);
    char stored[MAX_ACCOUNT];
    if (length == account.size() && length <= MAX_ACCOUNT && file.size() == sizeof(header) + length &&
        file.read(stored, length) == static_cast<int>(length) && account.compare(0, length, stored, length) == 0) {
      mask = header[1];
    }
  }
  file.close();
  return mask;
}

bool StatsSyncClient::Unsupported::save(const uint8_t mask) {
  if (mask == 0) return !Storage.exists(PATH) || Storage.remove(PATH);
  const std::string account = SyncRequest::account();
  // Marks for an overlong account are not kept: the endpoint is just retried, never wrongly skipped.
  if (account.size() > MAX_ACCOUNT) return false;
  Storage.mkdir("/.crosspoint");
  HalFile file = Storage.open(PATH, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file) return false;
  const uint8_t header[4] = {VERSION, mask, static_cast<uint8_t>(account.size() & 0xff),
                             static_cast<uint8_t>(account.size() >> 8)};
  const bool ok = file.write(header, sizeof(header)) == sizeof(header) &&
                  file.write(account.data(), account.size()) == account.size();
  file.close();
  return ok;
}

bool StatsSyncClient::offered(SyncRequest& sync, const std::string& documentHash) {
  if (KOREADER_STORE.getServerType() == KOReaderServerType::KOSYNC || !KOREADER_STORE.hasCredentials() ||
      documentHash.empty() || !sync.ready()) {
    return false;
  }
  return sync.supportsDeltaSync(KOREADER_STORE.getBaseUrl() + "/api/v1/bookmarks/" + documentHash +
                                "?cursor=0&limit=1");
}

StatsSyncClient::StatsSyncClient(SyncRequest& sync, const bool offered, const Mode mode)
    : sync(sync), isOffered(offered), mode(mode), marks(offered ? Unsupported::load() : 0) {}

bool StatsSyncClient::skip(const Endpoint endpoint, Outcome& outcome) const {
  if (!isOffered) {
    outcome = Outcome::NOT_OFFERED;
    return true;
  }
  if (mode == Mode::SLEEP && (marks & markBit(endpoint))) {
    outcome = Outcome::UNSUPPORTED;
    return true;
  }
  return false;
}

StatsSyncClient::Outcome StatsSyncClient::finish(const Endpoint endpoint, const int status, const bool acknowledged) {
  if (status == 200 && acknowledged) {
    if (marks & markBit(endpoint)) {
      marks &= static_cast<uint8_t>(~markBit(endpoint));
      if (!Unsupported::save(marks)) LOG_ERR("RSS", "Could not clear unsupported mark");
    }
    return Outcome::OK;
  }
  if (status == 401) return Outcome::SIGN_IN_FAILED;
  if (status == 404 && endpoint == Endpoint::BOOK_ACTIVITY) return Outcome::NOT_FOUND;
  if (status == 404) {
    if (!(marks & markBit(endpoint))) {
      marks |= markBit(endpoint);
      if (!Unsupported::save(marks)) LOG_ERR("RSS", "Could not save unsupported mark");
    }
    return Outcome::UNSUPPORTED;
  }
  return Outcome::TRANSIENT;
}

StatsSyncClient::Outcome StatsSyncClient::get(const Endpoint endpoint, const std::string& path, JsonDocument& doc,
                                              const JsonDocument& filter, const uint8_t nestingLimit,
                                              const size_t maxBody) {
  Outcome outcome;
  if (skip(endpoint, outcome)) {
    doc.clear();
    return outcome;
  }
  const int status = sync.exchange(SyncRequest::Method::GET, KOREADER_STORE.getBaseUrl() + path, 0, doc, filter,
                                   nestingLimit, maxBody);
  return finish(endpoint, status, true);
}

const char* StatsSyncClient::body() const { return sync.body(); }

StatsSyncClient::Outcome StatsSyncClient::put(const Endpoint endpoint, const std::string& path, const size_t length,
                                              JsonDocument& response) {
  Outcome outcome;
  if (skip(endpoint, outcome)) {
    response.clear();
    return outcome;
  }
  JsonDocument filter;
  filter["until"] = true;
  filter["counter_ids"] = true;
  const int status = sync.exchange(SyncRequest::Method::PUT, KOREADER_STORE.getBaseUrl() + path, length, response,
                                   filter, ACK_NESTING, ACK_MAX_BODY);
  return finish(endpoint, status, (response["counter_ids"] | 0) == 1);
}

#endif
