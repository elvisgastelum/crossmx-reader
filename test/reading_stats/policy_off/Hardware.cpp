// What both trees need of the device and nothing more: the fake deep sleep and the dating hook.
#include <PowerManager.h>

#include "FakeHardware.h"
#include "Firmware.h"

namespace freeink {
bool PowerManager::armPowerButtonWakeup() { return fake_hw::op("arm"), true; }
void PowerManager::powerDownRailsForSleep() { fake_hw::op("rails"); }
void PowerManager::deepSleep() {
  fake_hw::op("sleep");
  throw Asleep{};
}
void PowerManager::deepSleepUntilPowerButton() {
  fake_hw::op("sleep after release");
  throw Asleep{};
}
}  // namespace freeink

namespace firmware {
std::vector<int64_t> published;
void onPublished(const heldSessions::Held&, const int64_t datedStart) { published.push_back(datedStart); }
}  // namespace firmware
