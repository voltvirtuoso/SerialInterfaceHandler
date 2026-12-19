#pragma once
#include "FreeRTOS.h"
inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutex() { return new std::recursive_mutex(); }
inline void xSemaphoreTakeRecursive(SemaphoreHandle_t m, uint32_t) { static_cast<std::recursive_mutex*>(m)->lock(); }
inline void xSemaphoreGiveRecursive(SemaphoreHandle_t m) { static_cast<std::recursive_mutex*>(m)->unlock(); }
inline void vSemaphoreDelete(SemaphoreHandle_t m) { delete static_cast<std::recursive_mutex*>(m); }
