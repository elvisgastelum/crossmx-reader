#include <Arduino.h>
#include <TrustedTime.h>
#include <WiFi.h>
#include <gtest/gtest.h>

#include "WifiCredentialStore.h"
#include "network/WifiJoin.h"

// Without the reading-stats flag there is no NetworkTime: a join asks through trustedtime::startSync().
TEST(WifiJoinFlagOffTest, RequestNetworkTimeStartsTheTrustedTimeSync) {
  fake::startSyncCalls = 0;
  wifiJoin::requestNetworkTime();
  EXPECT_EQ(fake::startSyncCalls, 1);
}

TEST(WifiJoinFlagOffTest, AJoinedNetworkAsksForTheTimeOnce) {
  fake_wifi::reset();
  fake_store::saved = {{"Home", "pw"}};
  fake_store::last.clear();
  fake_wifi::joinAfter["Home"] = 500;
  fake::startSyncCalls = 0;

  EXPECT_EQ(wifiJoin::join({.pick = wifiJoin::Pick::LAST_THEN_OTHER, .logTag = "T"}), wifiJoin::Result::JOINED);
  EXPECT_EQ(fake::startSyncCalls, 1);
}

TEST(WifiJoinFlagOffTest, AFailedJoinDoesNotAsk) {
  fake_wifi::reset();
  fake_store::saved = {{"Home", "pw"}};
  fake_store::last.clear();
  fake::startSyncCalls = 0;

  EXPECT_EQ(wifiJoin::join({.pick = wifiJoin::Pick::LAST_THEN_OTHER, .logTag = "T"}), wifiJoin::Result::FAILED);
  EXPECT_EQ(fake::startSyncCalls, 0);
}
