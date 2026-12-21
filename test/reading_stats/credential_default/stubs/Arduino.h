// Host stub: just the Arduino String that ArduinoJson and the stores use.
#pragma once
#include <cstddef>
#include <string>

class String {
 public:
  String() = default;
  String(const char* s) : value(s ? s : "") {}
  String(const std::string& s) : value(s) {}

  String& operator=(const char* s) {
    value = s ? s : "";
    return *this;
  }
  bool concat(const char* s) {
    value += s;
    return true;
  }
  const char* c_str() const { return value.c_str(); }
  size_t length() const { return value.length(); }
  bool isEmpty() const { return value.empty(); }

 private:
  std::string value;
};
