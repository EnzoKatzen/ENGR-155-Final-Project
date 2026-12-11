#pragma once

#include "stdlib.h"
#include "stdbool.h"

#include "stm32l4xx_hal.h"

// Countdown game clock driven by the 1 ms SysTick interrupt (through HAL_SYSTICK_Callback,
// which gameClock.c implements). It can run at normal or half speed.

// Starts counting down from lengthMs at normal speed, replacing any countdown in progress.
// Returns HAL_ERROR if lengthMs is too large to represent (over about 24 days).
HAL_StatusTypeDef gameClockInit(uint32_t lengthMs);

// Slow speed runs this many times slower than normal
#define GAME_CLOCK_SLOW_FACTOR 2

// true: count down at half speed | false: normal speed. Safe to call from an interrupt.
void gameClockSetSlow(bool slow);

// Game time left in ms, rounded up; 0 once the clock has run out.
uint32_t gameClockRemainingMs(void);
