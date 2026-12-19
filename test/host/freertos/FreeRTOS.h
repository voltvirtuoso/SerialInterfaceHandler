#pragma once
// Host stand-in for FreeRTOS: tasks are real threads, mutexes are std::recursive_mutex.
#include <thread>
#include <mutex>
#include <chrono>
#include <cstdint>
typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef void* TaskHandle_t;
typedef void* SemaphoreHandle_t;
typedef void (*TaskFunction_t)(void*);
#define tskNO_AFFINITY (-1)
#define portMAX_DELAY 0xFFFFFFFFu
#define pdPASS 1
#define pdMS_TO_TICKS(ms) (ms)
