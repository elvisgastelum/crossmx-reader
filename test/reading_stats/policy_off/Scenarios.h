#pragma once
#include <string>
#include <vector>

// The clock flow of the firmware as lines "group.case = result", with the setting "Keep clock during sleep" off.
// The same Scenarios.cpp is compiled against the current tree and against commit 69c6f563: it uses only calls
// that both have. An enum value it does not know prints "?", so a new state fails the comparison.
std::vector<std::string> policyOffScenarios();

// All fake state cleared and the clock code powered on, as every scenario starts. For tests that run their own flow.
void policyOffReset();
