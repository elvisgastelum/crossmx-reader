#include "EdgeLightSlide.h"

#include <BoardConfig.h>

#if FREEINK_CAP_TOUCH && FREEINK_CAP_FRONTLIGHT
#include <HalFrontlight.h>
#include <Logging.h>

#include <optional>

#include "CrossPointSettings.h"
#include "util/SlideSwitch.h"

namespace {
// One slide at a time, so plain file state is enough.
struct Slide {
  EdgeSlideEdge edge = EdgeSlideEdge::None;
  bool inert = false;    // Nothing to apply or save.
  bool stopped = false;  // The light was switched elsewhere mid-drag; that wins.
  bool offBySlide = false;
  bool reachedZero = false;
  uint8_t start = 0;
  uint8_t applied = 0;  // Last level written; for brightness the last lit level.
};
Slide slide;
// Set after a lift so a second loop on the lift frame does not start a new slide.
bool liftHandled = false;

void begin(const EdgeSlideEdge edge) {
  slide = Slide{};
  slide.edge = edge;
  const bool warmth = edge == EdgeSlideEdge::Right;
  // The enable gate blocks a light that is off, and
  // MappedInputManager::edgeSlideAvailable() never claims the right edge
  // without a warmth channel; this covers a claim made on the frame either
  // changed.
  slide.inert = !Frontlight.isOn() || (warmth && !Frontlight.hasColorTemperature());
  slide.start = warmth ? Frontlight.warmth() : Frontlight.brightness();
  slide.applied = slide.start;
}

void apply(const int deltaPercent) {
  // Lit while this slide had it off, or off when it did not: switched elsewhere.
  if (Frontlight.isOn() == slide.offBySlide) slide.stopped = true;
  if (slide.stopped) return;
  if (slide.edge == EdgeSlideEdge::Right) {
    const uint8_t warmth = edgeSlideWarmth(slide.start, deltaPercent);
    if (warmth == slide.applied) return;
    slide.applied = warmth;
    Frontlight.setWarmth(warmth);
    return;
  }
  // A light owned by the slide switch is never switched here, as in the light panel.
  const EdgeLightLevel level = edgeSlideBrightness(slide.start, deltaPercent, slide.applied, !slideSwitchOwnsLight());
  if (!level.on) {
    if (slide.offBySlide) return;
    slide.offBySlide = true;
    slide.reachedZero = true;
    Frontlight.setOn(false);
    return;
  }
  // Level first, so turning back on writes the new level, not the old one.
  if (level.percent != slide.applied) {
    slide.applied = level.percent;
    Frontlight.setBrightness(level.percent);
  }
  if (slide.offBySlide) {
    slide.offBySlide = false;
    Frontlight.setOn(true);
  }
}

void finish(const bool canSave) {
  const bool warmth = slide.edge == EdgeSlideEdge::Right;
  const bool changed = !slide.inert && (slide.applied != slide.start || slide.reachedZero);
  const bool save = changed && canSave;
  if (save) {
    if (warmth) {
      saveLightSettings(SETTINGS.frontlightBrightness, slide.applied, std::nullopt);
    } else {
      saveLightSettings(slide.applied, SETTINGS.frontlightWarmth,
                        slide.reachedZero ? std::optional<bool>(Frontlight.isOn()) : std::nullopt);
    }
  }
  LOG_DBG("EDG", "Light slide %s: start %u, end %u%s, %s", warmth ? "warmth" : "brightness", slide.start, slide.applied,
          slide.reachedZero ? (Frontlight.isOn() ? " on" : " off") : "",
          save ? "saved" : (changed ? "not saved" : "unchanged"));
  slide = Slide{};
}
}  // namespace

void updateEdgeLightSlide(const EdgeSlideEdge edge, const int deltaPercent, const bool lifted, const bool canSave) {
  // A changed or cleared claim ends the previous slide, so a missed lift
  // frame still saves on the next loop.
  if (slide.edge != EdgeSlideEdge::None && slide.edge != edge) finish(canSave);
  if (edge == EdgeSlideEdge::None || !lifted) liftHandled = false;
  if (edge == EdgeSlideEdge::None || liftHandled) return;
  if (slide.edge == EdgeSlideEdge::None) begin(edge);
  if (!slide.inert) apply(deltaPercent);
  if (lifted) {
    finish(canSave);
    liftHandled = true;
  }
}
#endif
