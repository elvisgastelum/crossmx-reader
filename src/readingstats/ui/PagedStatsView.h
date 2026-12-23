#pragma once

#if CROSSMX_READING_STATS
#include <cstdint>

#include "BarChart.h"

class GfxRenderer;
class MappedInputManager;

namespace readingstats {

// Packs item heights into pages, in order. starts[p] receives the first item
// of page p; starts must hold one entry per item (at least one). An item taller
// than the page gets a page of its own. Returns the page count, at least 1.
constexpr uint8_t splitPages(const uint16_t* heights, const uint8_t count, const uint16_t pageHeight, uint8_t* starts) {
  starts[0] = 0;
  uint8_t pages = 1;
  uint32_t used = 0;
  for (uint8_t i = 0; i < count; ++i) {
    if (used > 0 && used + heights[i] > pageHeight) {
      starts[pages++] = i;
      used = 0;
    }
    used += heights[i];
  }
  return pages;
}

// Body shared by the stats screens: rows with a label column and a separate
// value column, headings, notes and bar charts, split into pages that Up/Down
// flip through. An empty or error state replaces the content with one message.
//
// Text is copied into fixed buffers when it is added and measured once per
// layout, so a repaint (page flip) never allocates. The view lives inside its
// activity: about 2 KB, freed when the screen closes.
class PagedStatsView {
 public:
  static constexpr uint8_t kMaxItems = 24;
  static constexpr uint8_t kLabelBytes = 48;
  static constexpr uint8_t kValueBytes = 32;
  static constexpr uint8_t kWhole = 0xFF;  // fit length of text that fits; draw all of it

  // Content. Each add returns false when the view is full. Text longer than
  // its buffer is cut at a UTF-8 boundary; text too wide for its column is
  // drawn shortened with an ellipsis. Once the screen is shown, change the
  // content only under RenderLock, because render reads it on its own task.
  void clear();
  bool addRow(const char* label, const char* value);
  bool addHeading(const char* text);
  // A wrapped paragraph. The text is not copied: pass a string that outlives
  // the view, such as tr().
  bool addNote(const char* text);
  // The chart is not copied and must outlive the view.
  bool addChart(const BarChartData* chart, uint16_t height);
  // A progress bar with its percent (0..100).
  bool addProgress(uint8_t percent);
  // Empty or error state: one centered, wrapped message shown instead of the
  // content. The text is not copied. nullptr returns to the content.
  void setStateMessage(const char* message);

  // Up/Down flip pages. Returns true when the page changed.
  bool handleInput(const MappedInputManager& input);

  // Draws the header, the current page and the button hints, then pushes the
  // frame. The first frame after open uses HALF_REFRESH to clear the previous
  // screen; page flips use FAST_REFRESH. confirmLabel: the Confirm hint, if the
  // screen gives Confirm an action.
  void render(GfxRenderer& renderer, const MappedInputManager& input, const char* title, const char* confirmLabel = "");

  // The current page and the button hints below the header (metrics.headerHeight),
  // without clearing the screen or pushing the frame. For a screen that draws its
  // own header; render() is this plus the header.
  void drawContent(GfxRenderer& renderer, const MappedInputManager& input, const char* confirmLabel = "");

  uint8_t pageCount() const { return pages_; }
  uint8_t currentPage() const { return page_; }
  uint8_t itemCount() const { return count_; }

 private:
  enum class Kind : uint8_t { Row, Heading, Note, Chart, Progress };
  struct Item {
    Kind kind = Kind::Row;
    uint8_t percent = 0;        // Progress only
    uint16_t height = 0;        // measured at layout
    uint8_t labelFit = kWhole;  // bytes of label drawn before the ellipsis, set at layout
    uint8_t valueFit = kWhole;  // same for value
    char label[kLabelBytes];    // Row label or Heading text, kept whole
    char value[kValueBytes];    // Row value, kept whole
    const char* note = nullptr;
    const BarChartData* chart = nullptr;
  };

  bool add(Kind kind);
  void layout(GfxRenderer& renderer, int width, int pageHeight);
  void renderBody(GfxRenderer& renderer, int x, int y, int width, int height) const;

  Item items_[kMaxItems];
  uint8_t starts_[kMaxItems] = {};
  uint8_t count_ = 0;
  uint8_t pages_ = 1;
  uint8_t page_ = 0;
  const char* stateMessage_ = nullptr;
  bool dirty_ = true;    // content changed since the last layout
  bool opened_ = false;  // first frame drawn
  int layoutWidth_ = 0;  // re-layout when the orientation changes
  int layoutHeight_ = 0;
};

}  // namespace readingstats
#endif
