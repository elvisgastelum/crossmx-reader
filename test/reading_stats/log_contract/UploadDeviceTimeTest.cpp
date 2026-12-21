// device_time in the session upload: raw time() once SNTP has set the clock this power-on, the trusted clock before.
#include <ArduinoJson.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <KOReaderCredentialStore.h>
#include <Preferences.h>
#include <SecureHttpClient.h>
#include <TrustedTime.h>
#include <esp_random.h>
#include <gtest/gtest.h>

#include <string>

#include "ClockPolicy.h"
#include "DeviceTime.h"
#include "TimeSource.h"
#include "sync/ReadingSessionLog.h"
#include "sync/SyncRequest.h"

namespace {
constexpr int64_t RAW = 1800000000;
constexpr int64_t FLOOR_AHEAD = RAW + 3600;  // the trusted floor, ahead of the raw clock
constexpr int64_t CHIP = RAW - 900;
const std::string DOC_ID = "0123456789abcdef0123456789abcdef";

class UploadDeviceTime : public ::testing::Test {
 protected:
  void SetUp() override {
    fake::reset();
    fake::chipNow = 0;
    fakehttp::reset();
    syncCredentials = SyncCredentials{};
    fake_nvs::storedSpan = 0;
    fake_nvs::opens = true;
    fake_nvs::writes = true;
    fake_random::next = 0xABCD1234;
    fake::rawTime = RAW;
    fake::now = FLOOR_AHEAD;
    timeSource::detail::rtc = timeSource::Record{};
    timeSource::begin();
    fake::keepsClock = false;
    readingSessionLog::setRawDeviceTime(deviceTime::forSystemClockBatch);
  }

  void TearDown() override { fake::keepsClock = false; }

  static void stepClock() { timeSource::recordStep(RAW - 50, RAW); }

  // Appends one session, uploads, and returns the one request body.
  static JsonDocument upload(const bool fromChip) {
    EXPECT_TRUE(readingSessionLog::append(DOC_ID, "/books/book.epub", "Book", RAW - 1200, fromChip, 600, 0, 100));
    fakehttp::reply(200, "{}");
    SyncRequest sync;
    readingSessionLog::upload(sync);
    JsonDocument body;
    EXPECT_EQ(fakehttp::requests.size(), 1u);
    if (!fakehttp::requests.empty()) EXPECT_FALSE(deserializeJson(body, fakehttp::requests[0].body));
    return body;
  }
};
}  // namespace

TEST_F(UploadDeviceTime, TrustedSpanSendsRawTimeNotTheFloor) {
  stepClock();
  ASSERT_TRUE(timeSource::snapshot().synced);
  const JsonDocument body = upload(false);
  EXPECT_EQ(body["device_time"].as<int64_t>(), RAW);
}

TEST_F(UploadDeviceTime, TrustedSpanSendsRawTimeEvenWhenTheClockStepsBack) {
  stepClock();
  fake::rawTime = RAW - 120;  // a later step back: the floor would hide it
  const JsonDocument body = upload(false);
  EXPECT_EQ(body["device_time"].as<int64_t>(), RAW - 120);
}

TEST_F(UploadDeviceTime, WithoutAStepThisPowerOnTheBatchSendsNoDeviceTime) {
  ASSERT_FALSE(timeSource::snapshot().synced);
  const JsonDocument body = upload(false);  // the floor is not a clock the dated sessions can be compared with
  EXPECT_FALSE(body["device_time"].is<int64_t>());
}

TEST_F(UploadDeviceTime, WithoutTheHookItAlwaysStaysTheTrustedClock) {
  readingSessionLog::setRawDeviceTime(nullptr);
  stepClock();
  const JsonDocument body = upload(false);
  EXPECT_EQ(body["device_time"].as<int64_t>(), FLOOR_AHEAD);
}

TEST_F(UploadDeviceTime, WithoutAStepAndNoFloorTheBatchSendsNoDeviceTime) {
  fake::now = 0;
  const JsonDocument body = upload(false);
  EXPECT_FALSE(body["device_time"].is<int64_t>());
}

TEST_F(UploadDeviceTime, AChipBatchStillSendsTheChipInATrustedSpan) {
  stepClock();
  fake::chipNow = CHIP;
  const JsonDocument body = upload(true);
  EXPECT_EQ(body["device_time"].as<int64_t>(), CHIP);
}

TEST_F(UploadDeviceTime, TheSessionsOfABatchAreSentUnchanged) {
  stepClock();
  const JsonDocument body = upload(false);
  EXPECT_EQ(body["items"][0]["started_at"].as<int64_t>(), RAW - 1200);
  EXPECT_EQ(body["items"][0]["ended_at"].as<int64_t>(), RAW - 600);
}

TEST_F(UploadDeviceTime, WithThePolicyOnASyncJustUnderSixHoursOldStillSendsRawTime) {
  fake::keepsClock = true;
  stepClock();
  fake::rawTime = RAW + clockPolicy::TRUST_S - 60;
  EXPECT_EQ(upload(false)["device_time"].as<int64_t>(), RAW + clockPolicy::TRUST_S - 60);
}

TEST_F(UploadDeviceTime, WithThePolicyOnASyncOverSixHoursOldLeavesDeviceTimeOut) {
  fake::keepsClock = true;
  stepClock();
  fake::rawTime = RAW + clockPolicy::TRUST_S + 60;
  EXPECT_FALSE(upload(false)["device_time"].is<int64_t>());
}
