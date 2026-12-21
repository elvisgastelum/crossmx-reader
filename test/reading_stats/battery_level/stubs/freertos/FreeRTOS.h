// Host stub: FreeRTOS handle types.
#pragma once
#include <cstdint>

using SemaphoreHandle_t = void*;
using TickType_t = uint32_t;
constexpr TickType_t portMAX_DELAY = 0xFFFFFFFF;
