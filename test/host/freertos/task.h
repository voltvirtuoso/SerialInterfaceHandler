#pragma once
#include "FreeRTOS.h"
inline void vTaskDelay(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
inline BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char*, uint32_t, void* arg, UBaseType_t, TaskHandle_t* out, BaseType_t) {
    static int id = 1;
    if (out) *out = (void*)(intptr_t)id++;
    std::thread(fn, arg).detach();
    return pdPASS;
}
inline void vTaskDelete(TaskHandle_t) {}
