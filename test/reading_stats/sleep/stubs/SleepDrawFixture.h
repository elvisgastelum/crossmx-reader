// Shared by the draw tests of the Full page (sleep/) and the band (sleep_band/): the data both screens load and
// the checks on what they draw. Include it once per test program: it defines the fakes below.
#pragma once
#include <GfxRenderer.h>
#include <I18n.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "FakeState.h"
#include "RecentBooksStore.h"
#include "readingstats/LocalStats.h"
#include "readingstats/StatsMerge.h"
#include "readingstats/StatsSource.h"
#include "readingstats/sync/StatsDeviceId.h"
#include "readingstats/sync/StatsPull.h"
#include "util/BookProgress.h"

namespace sleepdraw {
constexpr int32_t kToday = 9847;  // 2026-12-17, a Thursday
inline StatsCache::Summary local;
inline localStats::Today today;
inline int progress = -1;
inline bool otherReader = false;  // a cached snapshot of one other reader: 30 minutes on each of its last days
inline readingstats::FinishedTotals finished;  // the account count; not known by default
}  // namespace sleepdraw

bool localStats::load(StatsCache::Summary& out) {
  out = sleepdraw::local;
  return true;
}
readingstats::FinishedTotals StatsMerge::countFinished(int) { return sleepdraw::finished; }
localStats::Today localStats::today() { return sleepdraw::today; }
int loadBookProgress(const std::string&) { return sleepdraw::progress; }
std::string statsDeviceId::get() { return "AAAAAAAAAAAA"; }
bool StatsPull::loadInfo(Info& out) {
  out = Info{};
  out.deviceCount = 1;
  return sleepdraw::otherReader;
}
bool StatsPull::loadSummary(statsParsers::Summary& out, uint32_t*) {
  out = statsParsers::Summary{};
  out.deviceCount = 1;
  out.devicesTotal = 1;
  snprintf(out.devices[0].id, sizeof(out.devices[0].id), "BBBBBBBBBBBB");
  return sleepdraw::otherReader;
}
bool StatsPull::loadOverview(statsParsers::Overview&, uint32_t*) { return false; }
bool StatsPull::readDeviceStats(size_t, statsParsers::DeviceStats& out, uint32_t*) {
  out = statsParsers::DeviceStats{};
  snprintf(out.device.id, sizeof(out.device.id), "BBBBBBBBBBBB");
  out.lastDay = sleepdraw::kToday;
  std::fill(std::begin(out.daySeconds), std::end(out.daySeconds), 30 * 60);
  return sleepdraw::otherReader;
}

namespace sleepdraw {

struct Screen {
  int width, height;
};
constexpr Screen kScreens[] = {{480, 800}, {800, 480}};
constexpr Language kLanguages[] = {Language::EN, Language::ES};

class SleepDrawTest : public ::testing::Test {
 protected:
  // 42 minutes on each of the last seven days, one finished book; the clock is an estimate, so the note shows.
  void SetUp() override {
    fake::resetAll();
    I18N.setLanguage(Language::EN);
    local = StatsCache::Summary{};
    local.sessions = 7;
    local.seconds = 7 * 42 * 60;
    local.booksFinished = 1;
    local.firstDay = kToday - 6;
    local.lastDay = kToday;
    for (uint16_t i = 0; i < 7; i++) {
      local.days[i] = static_cast<uint16_t>(kToday - 6 + i);
      local.daySeconds[i] = 42 * 60;
    }
    local.dayCount = local.readingDays = local.run = local.longestRun = 7;
    today = {kToday, timeState::State::Estimated};
    progress = 64;
    otherReader = false;
    finished = {};
    RECENT_BOOKS.books = {{"/book.epub", "Dune", "", ""}};
  }
  void TearDown() override { I18N.setLanguage(Language::EN); }
};

inline bool drew(const GfxRenderer& renderer, const std::string& text) {
  return std::any_of(renderer.texts.begin(), renderer.texts.end(),
                     [&](const GfxRenderer::Text& t) { return t.text.find(text) != std::string::npos; });
}

// Every line is whole: inside the area from top to the bottom edge, not shortened, and not over another line.
inline void expectNoClippedLine(const GfxRenderer& renderer, const int top = 0) {
  const std::string where =
      std::to_string(renderer.getScreenWidth()) + "x" + std::to_string(renderer.getScreenHeight());
  EXPECT_FALSE(renderer.texts.empty()) << where;
  for (size_t i = 0; i < renderer.texts.size(); i++) {
    const auto& [text, box] = renderer.texts[i];
    EXPECT_GE(box.x, 0) << where << ": " << text;
    EXPECT_LE(box.x + box.width, renderer.getScreenWidth()) << where << ": " << text;
    EXPECT_GE(box.y, top) << where << ": " << text;
    EXPECT_LE(box.y + box.height, renderer.getScreenHeight()) << where << ": " << text;
    EXPECT_EQ(std::string::npos, text.find("\xe2\x80\xa6")) << where << ": " << text;
    for (size_t j = 0; j < i; j++) {
      const auto& [other, b] = renderer.texts[j];
      const bool apart =
          box.x + box.width <= b.x || b.x + b.width <= box.x || box.y + box.height <= b.y || b.y + b.height <= box.y;
      EXPECT_TRUE(apart) << where << ": " << text << " over " << other;
    }
  }
}

}  // namespace sleepdraw
