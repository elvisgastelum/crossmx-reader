#if CROSSMX_READING_STATS
#include "PagedStatsView.h"

#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <I18n.h>

#include <algorithm>
#include <cstring>

#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace readingstats {

namespace {
constexpr int kRowPadding = 10;      // total vertical padding of a row
constexpr int kHeadingPadding = 14;  // total vertical padding of a heading
constexpr int kNotePadding = 8;      // total vertical padding of a note
constexpr int kColumnGap = 16;       // between the label and the value of a row
constexpr int kProgressPadding = 8;  // total vertical padding of a progress bar
constexpr size_t kLineBytes = 128;   // longest wrapped line

// Copies up to srcLen bytes of src into dst (capacity cap), cutting at a UTF-8
// boundary so a multi-byte sequence is never split. nullptr copies "".
void copyText(char* dst, const size_t cap, const char* src, size_t srcLen = SIZE_MAX) {
  size_t n = 0;
  if (src != nullptr) {
    while (n < srcLen && src[n] != '\0') ++n;
  }
  if (n > cap - 1) n = cap - 1;
  // Stopping on a continuation byte (10xxxxxx) means the cut is mid-character.
  while (n > 0 && src != nullptr && src[n] != '\0' && n < srcLen && (static_cast<uint8_t>(src[n]) & 0xC0) == 0x80) --n;
  if (n > 0) memcpy(dst, src, n);
  dst[n] = '\0';
}

// Greedy word wrap into a stack line buffer; GfxRenderer::wrappedText returns
// a std::vector, which would allocate on every page flip. A word wider than the width gets
// its own line and may be clipped. Draws only when draw is true, so one routine
// measures and paints. Returns the line count.
int wrapText(const GfxRenderer& renderer, const int fontId, const char* text, const int x, const int y, const int width,
             const bool center, const bool draw) {
  const int lineHeight = renderer.getLineHeight(fontId);
  char line[kLineBytes];
  size_t lineLen = 0;
  line[0] = '\0';
  int lines = 0;

  const auto flush = [&]() {
    if (lineLen == 0) return;
    if (draw) {
      const int lineX = center ? x + (width - renderer.getTextWidth(fontId, line)) / 2 : x;
      renderer.drawText(fontId, lineX, y + lines * lineHeight, line);
    }
    ++lines;
    lineLen = 0;
    line[0] = '\0';
  };

  const char* p = text;
  while (p != nullptr && *p != '\0') {
    while (*p == ' ') ++p;
    const char* end = p;
    while (*end != '\0' && *end != ' ') ++end;
    if (end == p) break;
    const size_t wordLen = static_cast<size_t>(end - p);

    if (lineLen > 0) {
      // Try the word on the current line.
      char joined[kLineBytes];
      const size_t joinedLen = lineLen + 1 + wordLen;
      bool fits = false;
      if (joinedLen < kLineBytes) {
        memcpy(joined, line, lineLen);
        joined[lineLen] = ' ';
        memcpy(joined + lineLen + 1, p, wordLen);
        joined[joinedLen] = '\0';
        fits = renderer.getTextWidth(fontId, joined) <= width;
      }
      if (fits) {
        memcpy(line, joined, joinedLen + 1);
        lineLen = joinedLen;
        p = end;
        continue;
      }
      flush();
    }
    copyText(line, kLineBytes, p, wordLen);
    lineLen = strlen(line);
    p = end;
  }
  flush();
  return lines;
}

constexpr char kEllipsis[] = "\xe2\x80\xa6";  // U+2026, as truncatedText appends it
constexpr size_t kEllipsisBytes = sizeof(kEllipsis) - 1;
constexpr uint8_t kWholeText = PagedStatsView::kWhole;

// Bytes of text to keep before an ellipsis so it fits maxWidth, or kWholeText
// when it already fits. The text itself is never changed, so a later layout at
// another width starts from the whole text. truncatedText returns a
// std::string, which allocates; that is accepted because layout runs only after
// content or orientation changes, never on a page flip.
uint8_t fitLength(const GfxRenderer& renderer, const int fontId, const char* text, const int maxWidth,
                  const EpdFontFamily::Style style = EpdFontFamily::REGULAR) {
  if (renderer.getTextWidth(fontId, text, style) <= maxWidth) return kWholeText;
  // truncatedText keeps a prefix of the text and appends the ellipsis.
  const size_t size = renderer.truncatedText(fontId, text, maxWidth, style).size();
  return static_cast<uint8_t>(size > kEllipsisBytes ? std::min<size_t>(size - kEllipsisBytes, kWholeText - 1) : 0);
}

// The text as drawn: whole, or its first fit bytes plus the ellipsis in buf.
const char* fittedText(const char* text, const uint8_t fit, char* buf, const size_t cap) {
  if (fit == kWholeText) return text;
  const size_t kept = std::min<size_t>(fit, cap - kEllipsisBytes - 1);
  memcpy(buf, text, kept);
  memcpy(buf + kept, kEllipsis, kEllipsisBytes + 1);
  return buf;
}
}  // namespace

void PagedStatsView::clear() {
  count_ = 0;
  pages_ = 1;
  page_ = 0;
  stateMessage_ = nullptr;
  dirty_ = true;
}

bool PagedStatsView::add(const Kind kind) {
  if (count_ >= kMaxItems) return false;
  Item& item = items_[count_];
  item.label[0] = '\0';
  item.value[0] = '\0';
  item.note = nullptr;
  item.chart = nullptr;
  item.percent = 0;
  item.labelFit = kWhole;
  item.valueFit = kWhole;
  item.height = 0;
  item.kind = kind;
  ++count_;
  dirty_ = true;
  return true;
}

bool PagedStatsView::addRow(const char* label, const char* value) {
  if (!add(Kind::Row)) return false;
  Item& item = items_[count_ - 1];
  copyText(item.label, sizeof(item.label), label);
  copyText(item.value, sizeof(item.value), value);
  return true;
}

bool PagedStatsView::addHeading(const char* text) {
  if (!add(Kind::Heading)) return false;
  copyText(items_[count_ - 1].label, sizeof(Item::label), text);
  return true;
}

bool PagedStatsView::addNote(const char* text) {
  if (!add(Kind::Note)) return false;
  items_[count_ - 1].note = text;
  return true;
}

bool PagedStatsView::addChart(const BarChartData* chart, const uint16_t height) {
  if (chart == nullptr || !add(Kind::Chart)) return false;
  items_[count_ - 1].chart = chart;
  items_[count_ - 1].height = height;
  return true;
}

bool PagedStatsView::addProgress(const uint8_t percent) {
  if (!add(Kind::Progress)) return false;
  items_[count_ - 1].percent = percent;
  return true;
}

void PagedStatsView::setStateMessage(const char* message) {
  stateMessage_ = message;
  page_ = 0;
  dirty_ = true;
}

bool PagedStatsView::handleInput(const MappedInputManager& input) {
  if (stateMessage_ != nullptr || pages_ <= 1) return false;
  if (input.wasPressed(MappedInputManager::Button::NavPrevious) && page_ > 0) {
    --page_;
    return true;
  }
  if (input.wasPressed(MappedInputManager::Button::NavNext) && page_ + 1 < pages_) {
    ++page_;
    return true;
  }
  return false;
}

void PagedStatsView::layout(GfxRenderer& renderer, const int width, const int pageHeight) {
  uint16_t heights[kMaxItems];
  const int bodyLine = renderer.getLineHeight(UI_12_FONT_ID);
  const int noteLine = renderer.getLineHeight(UI_10_FONT_ID);

  for (uint8_t i = 0; i < count_; ++i) {
    Item& item = items_[i];
    switch (item.kind) {
      case Kind::Row: {
        item.valueFit = fitLength(renderer, UI_12_FONT_ID, item.value, width / 2);
        char value[kValueBytes + kEllipsisBytes];
        const int valueWidth =
            renderer.getTextWidth(UI_12_FONT_ID, fittedText(item.value, item.valueFit, value, sizeof(value)));
        item.labelFit = fitLength(renderer, UI_12_FONT_ID, item.label, width - valueWidth - kColumnGap);
        item.height = static_cast<uint16_t>(bodyLine + kRowPadding);
        break;
      }
      case Kind::Heading:
        item.labelFit = fitLength(renderer, UI_12_FONT_ID, item.label, width, EpdFontFamily::BOLD);
        item.height = static_cast<uint16_t>(bodyLine + kHeadingPadding);
        break;
      case Kind::Note:
        item.height = static_cast<uint16_t>(
            wrapText(renderer, UI_10_FONT_ID, item.note, 0, 0, width, false, false) * noteLine + kNotePadding);
        break;
      case Kind::Chart:
        break;  // height was given by the caller
      case Kind::Progress:
        item.height = static_cast<uint16_t>(renderer.getLineHeight(SMALL_FONT_ID) + kProgressPadding);
        break;
    }
    heights[i] = item.height;
  }

  pages_ = splitPages(heights, count_, static_cast<uint16_t>(std::max(0, pageHeight)), starts_);
  if (page_ >= pages_) page_ = pages_ - 1;
  dirty_ = false;
  layoutWidth_ = width;
  layoutHeight_ = pageHeight;
}

void PagedStatsView::renderBody(GfxRenderer& renderer, const int x, const int y, const int width,
                                const int height) const {
  if (stateMessage_ != nullptr) {
    const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
    const int lines = wrapText(renderer, UI_12_FONT_ID, stateMessage_, x, 0, width, true, false);
    const int top = y + std::max(0, (height - lines * lineHeight) / 2);
    wrapText(renderer, UI_12_FONT_ID, stateMessage_, x, top, width, true, true);
    return;
  }

  const uint8_t first = starts_[page_];
  const uint8_t last = page_ + 1 < pages_ ? starts_[page_ + 1] : count_;
  char labelBuf[kLabelBytes + kEllipsisBytes];
  char valueBuf[kValueBytes + kEllipsisBytes];
  int itemY = y;
  for (uint8_t i = first; i < last; ++i) {
    const Item& item = items_[i];
    switch (item.kind) {
      case Kind::Row: {
        const char* value = fittedText(item.value, item.valueFit, valueBuf, sizeof(valueBuf));
        renderer.drawText(UI_12_FONT_ID, x, itemY + kRowPadding / 2,
                          fittedText(item.label, item.labelFit, labelBuf, sizeof(labelBuf)));
        renderer.drawText(UI_12_FONT_ID, x + width - renderer.getTextWidth(UI_12_FONT_ID, value),
                          itemY + kRowPadding / 2, value);
        break;
      }
      case Kind::Heading:
        renderer.drawText(UI_12_FONT_ID, x, itemY + kHeadingPadding / 2,
                          fittedText(item.label, item.labelFit, labelBuf, sizeof(labelBuf)), true, EpdFontFamily::BOLD);
        break;
      case Kind::Note:
        wrapText(renderer, UI_10_FONT_ID, item.note, x, itemY + kNotePadding / 2, width, false, true);
        break;
      case Kind::Chart:
        BarChart::draw(renderer, x, itemY, width, item.height, *item.chart);
        break;
      case Kind::Progress:
        BarChart::drawProgress(renderer, x, itemY + kProgressPadding / 2, width, item.height - kProgressPadding,
                               item.percent);
        break;
    }
    itemY += item.height;
  }
}

void PagedStatsView::drawContent(GfxRenderer& renderer, const MappedInputManager& input, const char* confirmLabel) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int screenW = renderer.getScreenWidth();
  const int screenH = renderer.getScreenHeight();

  const int x = metrics.contentSidePadding;
  const int y = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int width = screenW - 2 * metrics.contentSidePadding;
  const int height = screenH - y - metrics.buttonHintsHeight - metrics.verticalSpacing;

  if (dirty_ || width != layoutWidth_ || height != layoutHeight_) layout(renderer, width, height);
  renderBody(renderer, x, y, width, height);

  const bool canFlip = stateMessage_ == nullptr;
  const auto labels = input.mapLabels(tr(STR_BACK), confirmLabel, canFlip && page_ > 0 ? tr(STR_DIR_UP) : "",
                                      canFlip && page_ + 1 < pages_ ? tr(STR_DIR_DOWN) : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void PagedStatsView::render(GfxRenderer& renderer, const MappedInputManager& input, const char* title,
                            const char* confirmLabel) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight}, title);
  drawContent(renderer, input, confirmLabel);
  renderer.displayBuffer(opened_ ? HalDisplay::FAST_REFRESH : HalDisplay::HALF_REFRESH);
  opened_ = true;
}

}  // namespace readingstats
#endif
