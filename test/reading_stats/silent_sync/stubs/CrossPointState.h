// Host stub: the last open book, empty until loadFromFile() reads it from the card.
#pragma once
#include <ArduinoJson.h>
#include <HalStorage.h>

#include <string>

struct CrossPointState {
  std::string openEpubPath;
  int loads = 0;

  static const char* getFilePath() { return "/.crosspoint/state.json"; }
  bool loadFromFile() {
    ++loads;
    JsonDocument doc;
    if (deserializeJson(doc, fake::contents(getFilePath()))) return false;
    openEpubPath = doc["openEpubPath"] | "";
    return true;
  }
};
inline CrossPointState APP_STATE;
