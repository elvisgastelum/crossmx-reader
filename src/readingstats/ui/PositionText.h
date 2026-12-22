#pragma once

#if CROSSMX_READING_STATS

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace readingstats {

// Two positions in a book as "38%" and "44%". With two decimals when both round to the same percent: a short move would
// read "from 44% to 44%".
struct PositionText {
  char from[12];
  char to[12];

  // 0.0 to 1.0
  PositionText(const float fromFraction, const float toFraction) {
    const float a = std::clamp(fromFraction, 0.0f, 1.0f) * 100.0f;
    const float b = std::clamp(toFraction, 0.0f, 1.0f) * 100.0f;
    const bool same = std::lround(a) == std::lround(b);
    write(from, a, same);
    write(to, b, same);
  }

 private:
  static void write(char (&out)[12], const float percent, const bool decimals) {
    if (decimals) {
      snprintf(out, sizeof(out), "%.2f%%", static_cast<double>(percent));
    } else {
      snprintf(out, sizeof(out), "%d%%", static_cast<int>(std::lround(percent)));
    }
  }
};

}  // namespace readingstats

#endif
