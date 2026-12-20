#include <ArduinoJson.h>
#include <HalStorage.h>
#include <SecureHttpClient.h>
#include <gtest/gtest.h>

#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "readingstats/held/HeldSessions.h"
#include "readingstats/session/SessionEvent.h"
#include "util/PluginEvents.h"
#include "util/PluginHttp.h"
#include "util/PluginLocations.h"

uint32_t millis() { return freeink::fakeNow; }
void sleepImageChanged(const char*) {}
namespace library {
bool isLibraryBookFile(std::string_view) { return false; }
bool markLibraryIndexDirty() { return true; }
}  // namespace library
namespace PluginLocations {
std::vector<Entry> entries;
std::vector<Entry> scanPlugins() { return entries; }
std::string findPluginDir(const char*) { return {}; }
}  // namespace PluginLocations

namespace {

using freeink::SecureHttpClient;

constexpr char OUTBOX[] = "/plugins/a/events.jsonl";
const std::string subscribesToAll =
    R"({"events":{"reader.session":{"request":{"url":"https://example.test/session?s={event.start_time}&e={event.end_time}"}},)"
    R"("reader.exit":{"request":{"url":"https://example.test/exit"}},)"
    R"("sleep.enter":{"request":{"url":"https://example.test/sleep"}}}})";
const std::string subscribesToExitOnly =
    R"({"events":{"reader.exit":{"request":{"url":"https://example.test/exit"}}}})";

void setup(const std::string& deviceJson) {
  Storage.files.clear();
  PluginLocations::entries.clear();
  freeink::fakeNow = 0;
  SecureHttpClient::sends = 0;
  SecureHttpClient::sent.clear();
  SecureHttpClient::replies.clear();
  PluginLocations::entries.push_back({"a", "/plugins/a", false, true, false});
  Storage.files["/plugins/a/device.json"] = deviceJson;
  Storage.files[OUTBOX] = "";
  pluginevents::refreshSubscriptions();
}

heldSessions::Held held() {
  heldSessions::Held out;
  out.rawStart = 400;
  out.seconds = 60;
  out.startBp = 1200;
  out.endBp = 1500;
  out.hasPluginDoc = true;
  for (size_t i = 0; i < heldSessions::DOC_BYTES; ++i) out.pluginDoc[i] = static_cast<uint8_t>(0xA0 + i);
  snprintf(out.path, sizeof(out.path), "/books/a.epub");
  snprintf(out.title, sizeof(out.title), "A Book");
  return out;
}

std::vector<JsonDocument> outboxLines() {
  std::vector<JsonDocument> out;
  std::istringstream in(Storage.files[OUTBOX]);
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    out.emplace_back();
    EXPECT_FALSE(deserializeJson(out.back(), line));
  }
  return out;
}

TEST(ReaderSessionEvent, ADatedSessionQueuesTheSameEventTheFlushWould) {
  setup(subscribesToAll);
  sessionEvent::emitDated(held(), 1780000000);

  const auto lines = outboxLines();
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(lines[0]["e"].as<std::string>(), "reader.session");
  const JsonObjectConst vars = lines[0]["vars"];
  EXPECT_EQ(vars["book"].as<std::string>(), "/books/a.epub");
  EXPECT_EQ(vars["document"].as<std::string>(), "a0a1a2a3a4a5a6a7a8a9aaabacadaeaf");
  EXPECT_EQ(vars["start_time"].as<std::string>(), "1780000000");  // the dated start, not the raw stamp 400
  EXPECT_EQ(vars["end_time"].as<std::string>(), "1780000060");    // start + duration
  EXPECT_EQ(vars["duration_seconds"].as<std::string>(), "60");
  EXPECT_EQ(vars["start_progress_bp"].as<std::string>(), "1200");
  EXPECT_EQ(vars["end_progress_bp"].as<std::string>(), "1500");
  EXPECT_EQ(vars["progress_scale"].as<std::string>(), "10000");
  EXPECT_EQ(vars.size(), 8u);  // the variables of the flush's event, no more
}

TEST(ReaderSessionEvent, NothingIsQueuedWithoutASubscriberTheDocumentOrAPath) {
  setup(subscribesToExitOnly);
  sessionEvent::emitDated(held(), 1780000000);
  EXPECT_TRUE(outboxLines().empty());

  setup(subscribesToAll);
  heldSessions::Held noDocument = held();
  noDocument.hasPluginDoc = false;
  sessionEvent::emitDated(noDocument, 1780000000);
  heldSessions::Held noPath = held();
  noPath.path[0] = '\0';
  sessionEvent::emitDated(noPath, 1780000000);
  EXPECT_TRUE(outboxLines().empty());
}

// A session dated now is queued after the events queued since it was read: delivery keeps emission order.
TEST(ReaderSessionEvent, ADatedSessionIsDeliveredAfterNewerEventsInEmissionOrder) {
  setup(subscribesToAll);
  const pluginevents::Var progress[] = {{"book", "/books/a.epub"}, {"percent", "40"}, {"end_percent", "45"}};
  pluginevents::emit(pluginevents::Event::ReaderExit, progress, 3);  // the newer progress event
  sessionEvent::emitDated(held(), 1780000000);                       // the session, dated afterwards

  const auto lines = outboxLines();
  ASSERT_EQ(lines.size(), 2u);
  EXPECT_EQ(lines[0]["e"].as<std::string>(), "reader.exit");
  EXPECT_EQ(lines[1]["e"].as<std::string>(), "reader.session");

  SecureHttpClient::replies = {{200, "", 1}, {200, "", 1}};
  pluginevents::drain(nullptr, 4, {4, 5000});  // no renderer: no toasts
  ASSERT_EQ(SecureHttpClient::sent.size(), 2u);
  EXPECT_NE(SecureHttpClient::sent[0].url.find("/exit"), std::string::npos);
  EXPECT_NE(SecureHttpClient::sent[1].url.find("/session"), std::string::npos);
  EXPECT_NE(SecureHttpClient::sent[1].url.find("s=1780000000&e=1780000060"), std::string::npos);
  EXPECT_TRUE(Storage.files[OUTBOX].empty() || !Storage.exists(OUTBOX));
}

}  // namespace
