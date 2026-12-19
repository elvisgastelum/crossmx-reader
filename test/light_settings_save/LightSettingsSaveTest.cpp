#include <gtest/gtest.h>

#include "LightSettingsSave.h"

namespace {
// Constant-expression use.
static_assert(decideLightSettingsSave({40, 50, 1}, 40, 50, std::nullopt).save == false,
              "decideLightSettingsSave must be constexpr");
}  // namespace

TEST(LightSettingsSave, NoChangeNoSave) {
  const LightSettingsSave r = decideLightSettingsSave({40, 50, 1}, 40, 50, std::nullopt);
  EXPECT_FALSE(r.save);
  EXPECT_EQ(r.write.brightness, 40);
  EXPECT_EQ(r.write.warmth, 50);
  EXPECT_EQ(r.write.on, 1);
}

TEST(LightSettingsSave, NoChangeWithSameOnNoSave) {
  const LightSettingsSave r = decideLightSettingsSave({40, 50, 1}, 40, 50, true);
  EXPECT_FALSE(r.save);
  EXPECT_EQ(r.write.brightness, 40);
  EXPECT_EQ(r.write.warmth, 50);
  EXPECT_EQ(r.write.on, 1);
}

TEST(LightSettingsSave, BrightnessChangeSaves) {
  const LightSettingsSave r = decideLightSettingsSave({40, 50, 1}, 70, 50, std::nullopt);
  EXPECT_TRUE(r.save);
  EXPECT_EQ(r.write.brightness, 70);
  EXPECT_EQ(r.write.warmth, 50);
  EXPECT_EQ(r.write.on, 1);
}

TEST(LightSettingsSave, WarmthChangeSaves) {
  const LightSettingsSave r = decideLightSettingsSave({40, 50, 1}, 40, 20, std::nullopt);
  EXPECT_TRUE(r.save);
  EXPECT_EQ(r.write.brightness, 40);
  EXPECT_EQ(r.write.warmth, 20);
  EXPECT_EQ(r.write.on, 1);
}

TEST(LightSettingsSave, OnGivenAndDifferentSaves) {
  const LightSettingsSave r = decideLightSettingsSave({40, 50, 0}, 40, 50, true);
  EXPECT_TRUE(r.save);
  EXPECT_EQ(r.write.brightness, 40);
  EXPECT_EQ(r.write.warmth, 50);
  EXPECT_EQ(r.write.on, 1);
}

TEST(LightSettingsSave, TurningOffKeepsBrightness) {
  const LightSettingsSave r = decideLightSettingsSave({40, 50, 1}, 40, 50, false);
  EXPECT_TRUE(r.save);
  EXPECT_EQ(r.write.brightness, 40);
  EXPECT_EQ(r.write.warmth, 50);
  EXPECT_EQ(r.write.on, 0);
}

TEST(LightSettingsSave, OnOmittedLeavesStoredOnUntouched) {
  const LightSettingsSave onStored = decideLightSettingsSave({40, 50, 1}, 70, 50, std::nullopt);
  EXPECT_TRUE(onStored.save);
  EXPECT_EQ(onStored.write.brightness, 70);
  EXPECT_EQ(onStored.write.warmth, 50);
  EXPECT_EQ(onStored.write.on, 1);

  const LightSettingsSave offStored = decideLightSettingsSave({40, 50, 0}, 70, 50, std::nullopt);
  EXPECT_TRUE(offStored.save);
  EXPECT_EQ(offStored.write.brightness, 70);
  EXPECT_EQ(offStored.write.warmth, 50);
  EXPECT_EQ(offStored.write.on, 0);
}

TEST(LightSettingsSave, OnOmittedDifferentLiveStateDoesNotSave) {
  const LightSettingsSave r = decideLightSettingsSave({60, 50, 1}, 60, 50, std::nullopt);
  EXPECT_FALSE(r.save);
  EXPECT_EQ(r.write.brightness, 60);
  EXPECT_EQ(r.write.warmth, 50);
  EXPECT_EQ(r.write.on, 1);
}

TEST(LightSettingsSave, ZeroBrightnessFlooredToMin) {
  const LightSettingsSave r = decideLightSettingsSave({0, 50, 0}, 0, 50, std::nullopt);
  EXPECT_TRUE(r.save);
  EXPECT_EQ(r.write.brightness, LIGHT_MIN_BRIGHTNESS);
  EXPECT_EQ(r.write.warmth, 50);
  EXPECT_EQ(r.write.on, 0);
}

TEST(LightSettingsSave, FlooredBrightnessEqualToStoredNoSave) {
  const LightSettingsSave r = decideLightSettingsSave({1, 50, 0}, 0, 50, std::nullopt);
  EXPECT_FALSE(r.save);
  EXPECT_EQ(r.write.brightness, 1);
  EXPECT_EQ(r.write.warmth, 50);
  EXPECT_EQ(r.write.on, 0);
}

TEST(LightSettingsSave, StoredOnFlagOtherThanOneComparedRaw) {
  const LightSettingsSave r = decideLightSettingsSave({40, 50, 2}, 40, 50, true);
  EXPECT_TRUE(r.save);
  EXPECT_EQ(r.write.brightness, 40);
  EXPECT_EQ(r.write.warmth, 50);
  EXPECT_EQ(r.write.on, 1);
}

TEST(LightSettingsSave, PanelExitReproduction) {
  // User only dragged brightness 60 -> 30 with the light already on; lamp untouched, so on is omitted.
  const LightSettingsSave dragged = decideLightSettingsSave({60, 45, 1}, 30, 45, std::nullopt);
  EXPECT_TRUE(dragged.save);
  EXPECT_EQ(dragged.write.brightness, 30);
  EXPECT_EQ(dragged.write.warmth, 45);
  EXPECT_EQ(dragged.write.on, 1);

  // User toggled the lamp off and nothing else; on=false is passed.
  const LightSettingsSave toggledOff = decideLightSettingsSave({60, 45, 1}, 60, 45, false);
  EXPECT_TRUE(toggledOff.save);
  EXPECT_EQ(toggledOff.write.brightness, 60);
  EXPECT_EQ(toggledOff.write.warmth, 45);
  EXPECT_EQ(toggledOff.write.on, 0);
}
