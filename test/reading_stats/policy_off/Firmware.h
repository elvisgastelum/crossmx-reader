// The few steps src/main.cpp does itself around the clock code. Scenarios.cpp calls only these, so the same scenarios
// run on both trees: FirmwareBaseline.cpp mirrors src/main.cpp of commit 69c6f563, FirmwareNow.cpp the current one.
// If a main.cpp step changes, change the matching function here; a scenario result never changes for it.
#pragma once
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <vector>

#include "readingstats/held/HeldSessions.h"

// Stands in for the deep sleep: the device does not come back from it.
struct Asleep {};

namespace firmware {

// setup() from the power rails to powerManager.begin(): what the hardware sees before the wake reason is known.
// Throws Asleep where setup() would sleep again.
void start();

// Every path into deep sleep. panelAwake: the start probed the panel and no display call followed.
void sleep(bool wakeOnHeldButton, bool panelAwake = false);

// setup() from the clock floor to the reading-stats hooks: the time source, the manual clock, dating and the upload.
void bootClock();

// A power loss: the RTC memory the clock code keeps is gone.
void clearRtc();

// The long date the header draws centered on its status strip. False when it cannot be made.
bool headerDate(char* buf, size_t size, const struct tm& date);

// The dating hook of bootClock(): notes the dated start that the plugin event would carry.
void onPublished(const heldSessions::Held& held, int64_t datedStart);
extern std::vector<int64_t> published;

}  // namespace firmware
