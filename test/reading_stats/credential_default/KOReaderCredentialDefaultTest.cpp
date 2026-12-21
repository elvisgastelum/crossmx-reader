// Sync Behavior default of the real KOReaderCredentialStore, loaded and saved by the real PersistableStore logic
// over a fake SD card.
#include <ArduinoJson.h>
#include <gtest/gtest.h>

#include <string>

#include "HalStorage.h"
#include "KOReaderCredentialStore.h"

namespace {

constexpr const char* kPath = "/.crosspoint/koreader.json";

// What a store that nothing touched yet answers, read before main() and so before any setter.
const KOReaderSyncBehavior untouchedBehavior = KOREADER_STORE.getSyncBehavior();

// Puts the process-wide store back to its field defaults and empties the SD card.
void resetAll() {
  fake::files.clear();
  auto& store = KOREADER_STORE;
  store.setCredentials("", "");
  store.setServerUrl("");
  store.setServerType(KOReaderServerType::CROSSPOINT);
  store.setMatchMethod(DocumentMatchMethod::FILENAME);
  store.setSendMetadata(true);
  store.setSyncClippings(false);
  store.setSyncOnSleep(false);
  store.setSyncBehavior(untouchedBehavior);
  for (size_t i = 0; i < KOReaderCredentialStore::MAX_CUSTOM_HEADERS; ++i) store.setCustomHeader(i, "", "");
}

class KOReaderCredentialDefaultTest : public testing::Test {
 protected:
  void SetUp() override { resetAll(); }
  void TearDown() override { resetAll(); }

  static JsonDocument savedFile() {
    JsonDocument doc;
    EXPECT_EQ(deserializeJson(doc, fake::files[kPath]), DeserializationError::Ok);
    return doc;
  }
};

TEST_F(KOReaderCredentialDefaultTest, FreshLoginDefaultsToSmartAndKeepsItAfterReload) {
  auto& store = KOREADER_STORE;
  ASSERT_FALSE(fake::files.count(kPath));
  EXPECT_FALSE(store.loadFromFile());
  EXPECT_EQ(store.getSyncBehavior(), KOReaderSyncBehavior::SMART);

  store.setCredentials("reader", "secret");
  ASSERT_TRUE(store.saveToFile());
  EXPECT_EQ(savedFile()["syncBehavior"].as<int>(), 1);

  store.setSyncBehavior(KOReaderSyncBehavior::ASK_EVERY_TIME);
  ASSERT_TRUE(store.loadFromFile());
  EXPECT_EQ(store.getSyncBehavior(), KOReaderSyncBehavior::SMART);
  EXPECT_EQ(store.getUsername(), "reader");
  EXPECT_EQ(store.getPassword(), "secret");
}

TEST_F(KOReaderCredentialDefaultTest, ExistingFileWithoutTheKeyAsksEveryTimeAndResavesZero) {
  for (const int cfgVersion : {1, 2, 3}) {
    SCOPED_TRACE("cfgVersion " + std::to_string(cfgVersion));
    resetAll();
    fake::files[kPath] = "{\"cfgVersion\":" + std::to_string(cfgVersion) +
                         ",\"username\":\"reader\",\"password_obf\":\"o:secret\",\"serverUrl\":\"sync.example.org\"}";
    auto& store = KOREADER_STORE;
    ASSERT_EQ(store.getSyncBehavior(), KOReaderSyncBehavior::SMART);

    ASSERT_TRUE(store.loadFromFile());
    EXPECT_EQ(store.getSyncBehavior(), KOReaderSyncBehavior::ASK_EVERY_TIME);
    EXPECT_EQ(store.getUsername(), "reader");
    const JsonDocument saved = savedFile();
    ASSERT_FALSE(saved["syncBehavior"].isNull());
    EXPECT_EQ(saved["syncBehavior"].as<int>(), 0);

    store.setSyncBehavior(KOReaderSyncBehavior::SMART);
    ASSERT_TRUE(store.loadFromFile());
    EXPECT_EQ(store.getSyncBehavior(), KOReaderSyncBehavior::ASK_EVERY_TIME);
  }
}

TEST_F(KOReaderCredentialDefaultTest, InvalidValueAsksEveryTime) {
  const char* values[] = {"2", "255", "300", "-1", "\"smart\"", "null", "true"};
  for (const char* value : values) {
    SCOPED_TRACE(value);
    resetAll();
    fake::files[kPath] = std::string(
                             "{\"cfgVersion\":3,\"username\":\"reader\",\"password_obf\":\"o:secret\","
                             "\"serverType\":0,\"syncBehavior\":") +
                         value + "}";
    auto& store = KOREADER_STORE;
    ASSERT_EQ(store.getSyncBehavior(), KOReaderSyncBehavior::SMART);

    ASSERT_TRUE(store.loadFromFile());
    EXPECT_EQ(store.getSyncBehavior(), KOReaderSyncBehavior::ASK_EVERY_TIME);

    store.setSyncBehavior(KOReaderSyncBehavior::SMART);
    ASSERT_TRUE(store.loadFromFile());
    EXPECT_EQ(store.getSyncBehavior(), KOReaderSyncBehavior::ASK_EVERY_TIME);
  }
}

TEST_F(KOReaderCredentialDefaultTest, SavedChoiceIsRespectedAndSurvivesSaveAndReload) {
  struct Choice {
    int value;
    KOReaderSyncBehavior behavior;
    KOReaderSyncBehavior opposite;
  };
  const Choice choices[] = {
      {0, KOReaderSyncBehavior::ASK_EVERY_TIME, KOReaderSyncBehavior::SMART},
      {1, KOReaderSyncBehavior::SMART, KOReaderSyncBehavior::ASK_EVERY_TIME},
  };
  for (const Choice& choice : choices) {
    SCOPED_TRACE(choice.value);
    resetAll();
    fake::files[kPath] =
        "{\"cfgVersion\":3,\"username\":\"reader\",\"password_obf\":\"o:secret\","
        "\"serverUrl\":\"sync.example.org\",\"serverType\":1,\"syncBehavior\":" +
        std::to_string(choice.value) + "}";
    auto& store = KOREADER_STORE;
    store.setSyncBehavior(choice.opposite);

    ASSERT_TRUE(store.loadFromFile());
    EXPECT_EQ(store.getSyncBehavior(), choice.behavior);
    EXPECT_EQ(store.getUsername(), "reader");
    EXPECT_EQ(store.getServerUrl(), "sync.example.org");
    EXPECT_EQ(store.getServerType(), KOReaderServerType::KOSYNC);

    ASSERT_TRUE(store.saveToFile());
    EXPECT_EQ(savedFile()["syncBehavior"].as<int>(), choice.value);

    store.setSyncBehavior(choice.opposite);
    store.setCredentials("other", "other");
    store.setServerUrl("");
    ASSERT_TRUE(store.loadFromFile());
    EXPECT_EQ(store.getSyncBehavior(), choice.behavior);
    EXPECT_EQ(store.getUsername(), "reader");
    EXPECT_EQ(store.getPassword(), "secret");
    EXPECT_EQ(store.getServerUrl(), "sync.example.org");
  }
}

// Records what the code does today: an unreadable file is a failed load that leaves the store and the file alone.
TEST_F(KOReaderCredentialDefaultTest, CorruptJsonFailsTheLoadAndLeavesStoreAndFileUntouched) {
  const char* contents[] = {"{\"cfgVersion\":3,\"syncBehavior\":", "not json", ""};
  for (const char* content : contents) {
    SCOPED_TRACE(content);
    resetAll();
    fake::files[kPath] = content;
    auto& store = KOREADER_STORE;
    store.setCredentials("kept", "kept");

    store.setSyncBehavior(KOReaderSyncBehavior::SMART);
    EXPECT_FALSE(store.loadFromFile());
    EXPECT_EQ(store.getSyncBehavior(), KOReaderSyncBehavior::SMART);

    store.setSyncBehavior(KOReaderSyncBehavior::ASK_EVERY_TIME);
    EXPECT_FALSE(store.loadFromFile());
    EXPECT_EQ(store.getSyncBehavior(), KOReaderSyncBehavior::ASK_EVERY_TIME);

    EXPECT_EQ(store.getUsername(), "kept");
    EXPECT_EQ(fake::files[kPath], content);
  }
}

}  // namespace
