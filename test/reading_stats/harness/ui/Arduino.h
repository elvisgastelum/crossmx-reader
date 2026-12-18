// Host stub for reading-stats UI header tests: the Arduino names that the real
// BoardConfig.h and PersistableStore.h use. Functions are declared, not defined,
// so a test that calls one fails to link.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "driver/gpio.h"

inline constexpr uint8_t LOW = 0;
inline constexpr uint8_t HIGH = 1;
inline constexpr uint8_t INPUT = 0x01;
inline constexpr uint8_t OUTPUT = 0x03;
inline constexpr uint8_t INPUT_PULLUP = 0x05;
inline constexpr uint8_t INPUT_PULLDOWN = 0x09;

void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t value);
int digitalRead(uint8_t pin);
void delay(uint32_t ms);
unsigned long millis();

class HardwareSerial {};
extern HardwareSerial Serial;

void esp_sleep_config_gpio_isolate();
