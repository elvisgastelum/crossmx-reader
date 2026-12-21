"""Check that the keep-clock setting is on for old settings files and for out-of-range values.

Compiles the production field line and the production value branch of CrossPointSettings::fromJson()
against small host stubs.

Run: python3 test/test_keep_clock_setting.py (requires a C++20 compiler).
"""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
settings_list = (ROOT / "src/SettingsList.cpp").read_text()
settings_header = (ROOT / "src/CrossPointSettings.h").read_text()
settings_source = (ROOT / "src/CrossPointSettings.cpp").read_text()


def line(source, text):
    return next(candidate for candidate in source.splitlines() if text in candidate)


field = line(settings_header, "uint8_t keepClockInSleep")
start = settings_source.index("    } else {\n      const uint8_t fieldDefault")
branch_start = settings_source.index("{", start)
depth = 1
end = branch_start + 1
while depth:
    depth += (settings_source[end] == "{") - (settings_source[end] == "}")
    end += 1
value_branch = settings_source[branch_start:end]

assert 'Toggle(StrId::STR_RS_KEEP_CLOCK, &CrossPointSettings::keepClockInSleep, "keepClockInSleep"' in " ".join(
    settings_list.split()
), "the setting must be saved under the key keepClockInSleep"

program = f"""
#include <cassert>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

enum class SettingType {{ ENUM, TOGGLE, VALUE }};
struct Range {{ uint8_t min, max; }};
struct CrossPointSettings {{
{field}
}};
struct SettingInfo {{
  const char* key;
  SettingType type;
  uint8_t CrossPointSettings::* valuePtr;
  Range valueRange;
  std::vector<int> enumLabels() const {{ return {{}}; }}
}};
// Stands in for the JSON document: a missing key reads as the fallback.
struct Member {{
  const std::map<std::string, int>& values;
  std::string key;
  friend uint8_t operator|(const Member& member, uint8_t fallback) {{
    const auto found = member.values.find(member.key);
    return found == member.values.end() ? fallback : static_cast<uint8_t>(found->second);
  }}
}};
struct Doc {{
  std::map<std::string, int> values;
  Member operator[](const char* key) const {{ return {{values, key}}; }}
}};

CrossPointSettings load(const Doc& doc) {{
  CrossPointSettings s;
  const SettingInfo info{{"keepClockInSleep", SettingType::TOGGLE, &CrossPointSettings::keepClockInSleep, {{0, 1}}}};
  auto clamp = [](uint8_t val, uint8_t maxVal, uint8_t def) -> uint8_t {{ return val < maxVal ? val : def; }};
  {{
    {value_branch}
  }}
  return s;
}}

int main() {{
  assert(load({{}}).keepClockInSleep == 1 && "a file without the key keeps the setting on");
  assert(load({{{{{{"keepClockInSleep", 0}}}}}}).keepClockInSleep == 0);
  assert(load({{{{{{"keepClockInSleep", 1}}}}}}).keepClockInSleep == 1);
  assert(load({{{{{{"keepClockInSleep", 7}}}}}}).keepClockInSleep == 1 && "an out-of-range value loads the default");
  return 0;
}}
"""

with tempfile.TemporaryDirectory(prefix="keep-clock-setting-") as directory:
    source = Path(directory) / "test.cpp"
    executable = Path(directory) / "test"
    source.write_text(program)
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", str(source), "-o",
                    str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("Keep-clock setting load checks passed")
