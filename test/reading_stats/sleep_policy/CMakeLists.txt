# The pure sleep decision: no clock, no radio, no battery driver.
rs_add_test(SleepPolicyTest
  SOURCES SleepPolicyTest.cpp
          ${REPO_ROOT}/src/readingstats/power/SleepPolicy.cpp
  INCLUDES ${REPO_ROOT}/src/readingstats/power)
