#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

#include "EpdFont.h"
#include "builtinFonts/ubuntu_12_bold.h"

// The reader menu with "Go back to 38%": the label fits one row, and the other rows keep their order and have room.

namespace {

struct ThemeRow {
  int listInset;
  int listSidePadding;
  int listScrollWidth;
};

// As in ../ui/MenuLabelFitTest.cpp: the narrowest portrait width and the list metrics per theme.
constexpr int kNarrowestPortraitWidth = 480;
constexpr ThemeRow kThemes[] = {{0, 20, 4}, {20, 8, 4}, {20, 20, 4}};

int narrowestRowWidth() {
  int narrowest = kNarrowestPortraitWidth;
  for (const ThemeRow& t : kThemes) {
    narrowest =
        std::min(narrowest, kNarrowestPortraitWidth - 2 * t.listInset - 2 * t.listSidePadding - t.listScrollWidth);
  }
  return narrowest;
}

std::string readFile(const std::string& path) {
  std::ifstream in(std::string(REPO_ROOT_DIR) + path);
  return {std::istreambuf_iterator<char>(in), {}};
}

std::string translation(const std::string& language, const std::string& key) {
  const std::string yaml = "\n" + readFile("/lib/I18n/translations/" + language + ".yaml");
  const std::string prefix = "\n" + key + ": \"";
  const size_t start = yaml.find(prefix);
  if (start == std::string::npos) return "";
  const size_t text = start + prefix.size();
  return yaml.substr(text, yaml.find("\"\n", text) - text);
}

int textWidth(const std::string& text) {
  const EpdFont font(&ubuntu_12_bold);
  int w = 0, h = 0;
  font.getTextDimensions(text.c_str(), &w, &h);
  return w;
}

// The label keys of buildMenuItems() in the order it adds them, every optional row included.
std::vector<std::string> menuKeys() {
  const std::string source = readFile("/src/activities/reader/EpubReaderMenuActivity.cpp");
  const size_t start = source.find("void EpubReaderMenuActivity::buildMenuItems(");
  const std::string body = source.substr(start, source.find("\n}\n", start) - start);
  const std::regex row(R"(items\.push_back\(\{MenuAction::\w+, StrId::(\w+)\}\))");
  std::vector<std::string> keys;
  for (std::sregex_iterator it(body.begin(), body.end(), row), end; it != end; ++it) keys.push_back((*it)[1]);
  return keys;
}

TEST(ReaderMenuLabelFitTest, GoBackFitsOneRowAtEveryPercent) {
  const int budget = narrowestRowWidth();
  for (const char* language : {"english", "spanish"}) {
    const std::string format = translation(language, "STR_RS_GO_BACK_TO");
    ASSERT_NE(format.find("%d%%"), std::string::npos) << language;
    for (int percent = 0; percent <= 100; ++percent) {
      char text[40];  // GoBack::LABEL_SIZE
      ASSERT_LT(snprintf(text, sizeof(text), format.c_str(), percent), static_cast<int>(sizeof(text)));
      EXPECT_LE(textWidth(text), budget) << language << ": " << text;
    }
  }
}

TEST(ReaderMenuLabelFitTest, TheOtherRowsFitAsBefore) {
  const int budget = narrowestRowWidth();
  for (const char* language : {"english", "spanish"}) {
    for (const std::string& key : menuKeys()) {
      const std::string text = translation(language, key);
      ASSERT_FALSE(text.empty()) << language << " " << key;
      EXPECT_LE(textWidth(text), budget) << language << " " << key << ": " << text;
    }
  }
}

// The row array has a fixed size and is filled without a bounds check in buildScreen().
TEST(ReaderMenuLabelFitTest, TheRowArrayHoldsEveryRowPlusGoBack) {
  const std::vector<std::string> keys = menuKeys();
  ASSERT_FALSE(keys.empty());
  EXPECT_EQ(keys.front(), "STR_SELECT_CHAPTER");
  EXPECT_EQ(std::count(keys.begin(), keys.end(), "STR_RS_GO_BACK_TO"), 0);

  const std::string header = readFile("/src/activities/reader/EpubReaderMenuActivity.h");
  const std::regex capacity(R"(MAX_MENU_ITEMS = (\d+);)");
  std::vector<size_t> sizes;  // flag on, flag off
  for (std::sregex_iterator it(header.begin(), header.end(), capacity), end; it != end; ++it) {
    sizes.push_back(std::stoul((*it)[1]));
  }
  ASSERT_EQ(sizes.size(), 2u);
  EXPECT_GE(sizes[0], keys.size() + 1);
  EXPECT_GE(sizes[1], keys.size());
}

// Both menus put the entry in front, so the rows below it keep their order.
TEST(ReaderMenuLabelFitTest, BothMenusAddTheEntryInFront) {
  EXPECT_NE(readFile("/src/activities/reader/EpubReaderMenuActivity.cpp")
                .find("menuItems.insert(menuItems.begin(), MenuItem{MenuAction::GO_BACK,"),
            std::string::npos);
  EXPECT_NE(readFile("/src/activities/reader/EpubReaderActivity.cpp")
                .find("moreItems.insert(moreItems.begin(), {MA::GO_BACK,"),
            std::string::npos);
}

}  // namespace
