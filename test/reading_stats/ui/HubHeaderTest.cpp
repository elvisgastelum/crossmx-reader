#include <FreeInkUIIcon.h>
#include <I18n.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "EpdFont.h"
#include "builtinFonts/ubuntu_12_bold.h"
#include "builtinFonts/ubuntu_12_regular.h"
#include "builtinFonts/ubuntu_8_regular.h"
#include "components/icons/headerIcons.h"
#include "readingstats/ui/ReadingStatsMenuHeader.h"

// The sync icon in the corner of the hub header, through the SDK header and frame.

namespace {

namespace fui = freeink::ui;
using readingstats::HubCorner;

constexpr fui::FontId kSmall = 0;
constexpr fui::FontId kTitle = 2;
constexpr fui::ActionId kSync = 3;

// Measures with the fonts of the device and records what is drawn.
class Target final : public fui::DrawTarget {
 public:
  struct Text {
    std::string text;
    fui::Rect box;
    bool cut;
  };
  struct Bitmap {
    const void* data;
    fui::Rect rect;
    fui::Color color;
  };
  struct Fill {
    fui::Rect rect;
    fui::Paint paint;
  };
  std::vector<Text> texts;
  std::vector<Bitmap> bitmaps;
  std::vector<Fill> fills;

  static const EpdFontData* font(const fui::FontId id, const bool bold) {
    if (id != kTitle) return &ubuntu_8_regular;
    return bold ? &ubuntu_12_bold : &ubuntu_12_regular;
  }
  fui::Size measureText(const fui::FontId id, const char* text, const fui::TextStyle style) const override {
    int w = 0;
    int h = 0;
    if (text != nullptr && *text != '\0') EpdFont(font(id, style.bold)).getTextDimensions(text, &w, &h);
    return {static_cast<int16_t>(w), lineHeight(id)};
  }
  int16_t lineHeight(const fui::FontId id) const override { return static_cast<int16_t>(font(id, false)->advanceY); }
  void fill(const fui::Rect rect, const fui::Paint paint, uint8_t, uint8_t) override { fills.push_back({rect, paint}); }
  void stroke(fui::Rect, fui::Paint, uint8_t, uint8_t, uint8_t) override {}
  void line(fui::Point, fui::Point, uint8_t, fui::Paint) override {}
  void triangle(fui::Point, fui::Point, fui::Point, fui::Paint) override {}
  void text(const fui::Rect rect, const char* text, const fui::TextStyle style) override {
    const int16_t width = measureText(style.font, text, style).width;
    const int x = style.align == fui::TextAlign::Center ? rect.x + (rect.width - width) / 2 : rect.x;
    texts.push_back({text, {static_cast<int16_t>(x), rect.y, width, rect.height}, width > rect.width});
  }
  void bitmap(const fui::Rect rect, const fui::BitmapRef bitmap, fui::BitmapMode, const fui::Paint foreground,
              fui::Rotation) override {
    bitmaps.push_back({bitmap.data, rect, foreground.color});
  }
};

struct Screen {
  int16_t width, height;
};
constexpr Screen kScreens[] = {{480, 800}, {528, 792}, {800, 480}};
constexpr int16_t kTop = 10;
constexpr int16_t kHeight = 84;

class HubHeaderTest : public ::testing::Test {
 protected:
  void TearDown() override { I18N.setLanguage(Language::EN); }

  Target target;
  fui::InteractionBuffer<8> interactions;
  Screen screen = kScreens[0];
  bool centered = false;  // Classic
  bool touch = false;     // with a back button

  // As ReadingStatsMenuActivity::buildHeader(); the button place is that of BaseTheme::applyHeaderStatus().
  void draw(const HubCorner& corner) {
    target = Target{};
    fui::DeviceContext device;
    device.width = screen.width;
    device.height = screen.height;
    const fui::InputSnapshot input;
    fui::Frame<8> frame(target, device, input, interactions);
    fui::HeaderProps props;
    props.title = tr(STR_RS_HOME_ENTRY);
    props.titleText.font = kTitle;
    props.titleText.bold = true;
    props.titleText.align = centered ? fui::TextAlign::Center : fui::TextAlign::Left;
    props.subtitleText.font = kSmall;
    props.sidePadding = 18;
    props.leadingSize = 48;
    props.trailingSize = 48;
    props.actionOffsetY = 24;
    if (touch) {
      props.leadingIcon = fui::bitmapFromIcon(icon_header_back_32);
      props.leadingAction = 0xFFFF;
    }
    const fui::Rect band{0, kTop, screen.width, kHeight};
    char label[readingstats::kHubCornerLabelBytes];
    readingstats::setHubCorner(props, target, band, corner, kSync, label);
    fui::header(frame, band, props);
    frame.finish();
  }

  // What a tap reaches.
  fui::ActionId tap(const int x, const int y) {
    fui::InputSnapshot input;
    input.touchReleased = true;
    input.touchX = static_cast<int16_t>(x);
    input.touchY = static_cast<int16_t>(y);
    return interactions.route(input).action;
  }
  const Target::Bitmap& icon() const { return target.bitmaps.back(); }
  std::string labelText() const { return target.texts.size() == 2 ? target.texts[0].text : ""; }
};

TEST_F(HubHeaderTest, ATapOnTheIconSyncsAndATapBesideItDoesNot) {
  for (const Screen& s : kScreens) {
    screen = s;
    draw({.syncedTime = "14:18"});
    const fui::Rect box = icon().rect;
    EXPECT_EQ(kSync, tap(box.x + box.width / 2, box.y + box.height / 2));
    // The whole 48 px button takes the tap: 8 px around the 32 px icon.
    EXPECT_EQ(kSync, tap(box.x - 7, box.y - 7));
    EXPECT_EQ(kSync, tap(box.right() + 6, box.bottom() + 6));
    EXPECT_NE(kSync, tap(box.x - 12, box.y + 10));
    EXPECT_NE(kSync, tap(40, box.y + 10));
    EXPECT_NE(kSync, tap(box.x, kTop + kHeight + 20));
    EXPECT_GT(box.x, s.width * 3 / 4);
  }
}

TEST_F(HubHeaderTest, FocusDrawsTheIconInverted) {
  draw({.syncedTime = "14:18"});
  EXPECT_EQ(fui::Color::Black, icon().color);
  const void* const refresh = icon().data;

  draw({.syncedTime = "14:18", .focused = true});
  EXPECT_EQ(refresh, icon().data);
  EXPECT_EQ(fui::Color::White, icon().color);
  const fui::Rect box = icon().rect;
  EXPECT_TRUE(std::any_of(target.fills.begin(), target.fills.end(), [&](const Target::Fill& fill) {
    return fill.paint.kind == fui::PaintKind::Solid && fill.paint.color == fui::Color::Black && fill.rect.x <= box.x &&
           fill.rect.y <= box.y && fill.rect.right() >= box.right() && fill.rect.bottom() >= box.bottom();
  }));
}

TEST_F(HubHeaderTest, WhileSyncingTheIconChangesAndTakesNoTap) {
  draw({.syncedTime = "14:18"});
  const void* const refresh = icon().data;
  draw({.syncedTime = "14:18", .focused = true, .syncing = true});
  EXPECT_NE(refresh, icon().data);
  EXPECT_EQ(fui::Color::White, icon().color);
  EXPECT_EQ(tr(STR_RS_SYNCING), labelText());
  const fui::Rect box = icon().rect;
  EXPECT_NE(kSync, tap(box.x + 10, box.y + 10));
}

TEST_F(HubHeaderTest, WithoutASyncOnlyTheIconShows) {
  draw({});
  EXPECT_EQ("", labelText());
  EXPECT_EQ(1u, target.texts.size());
  EXPECT_EQ(1u, target.bitmaps.size());
}

TEST_F(HubHeaderTest, TheTextOfTheApprovedDesign) {
  for (const bool center : {false, true}) {
    centered = center;
    draw({.syncedTime = "14:18"});
    EXPECT_EQ("Synced 14:18", labelText()) << center;
  }
}

// The title always shows whole, apart from the text, and the time shows on every screen.
TEST_F(HubHeaderTest, TitleTextAndIconStayApartOnEveryScreen) {
  for (const Screen& s : kScreens) {
    for (const bool center : {false, true}) {
      for (const bool back : {false, true}) {
        for (const Language language : {Language::EN, Language::ES}) {
          for (const char* time : {"14:18", "12:48 PM"}) {
            for (const bool syncing : {false, true}) {
              screen = s;
              centered = center;
              touch = back;
              I18N.setLanguage(language);
              draw({.syncedTime = time, .syncing = syncing});
              const std::string where = std::to_string(s.width) + (center ? " centered" : " left") +
                                        (back ? " back " : " ") + time + (language == Language::ES ? " es" : " en") +
                                        (syncing ? " syncing: " : ": ") + labelText();
              const Target::Text& title = target.texts.back();
              EXPECT_EQ(tr(STR_RS_HOME_ENTRY), title.text) << where;
              EXPECT_FALSE(title.cut) << where;
              EXPECT_LE(title.box.right(), icon().rect.x) << where;
              if (back) EXPECT_GE(title.box.x, target.bitmaps.front().rect.right()) << where;
              if (language == Language::EN && !syncing) EXPECT_EQ(std::string("Synced ") + time, labelText()) << where;
              if (!syncing) EXPECT_NE(std::string::npos, labelText().find(time)) << where;
              if (labelText().empty()) {  // "Sincronizando…" gives way on 480 px: the icon alone shows it
                EXPECT_TRUE(syncing && language == Language::ES && s.width == 480) << where;
                continue;
              }
              const Target::Text& label = target.texts.front();
              EXPECT_FALSE(label.cut) << where;
              EXPECT_LE(title.box.right(), label.box.x) << where;
              EXPECT_LE(label.box.right(), icon().rect.x - 8) << where;
            }
          }
        }
      }
    }
  }
}

}  // namespace
