#include "modules/gameClock.h"

//Time is kept in half-milliseconds so half speed is still a whole number per tick.
#define HALF_MS_PER_MS 2
#define HALF_MS_PER_TICK_NORMAL 2 //1 ms of game time per 1 ms tick
#define HALF_MS_PER_TICK_SLOW 1     //0.5 ms of game time per 1 ms tick
_Static_assert(HALF_MS_PER_TICK_NORMAL == GAME_CLOCK_SLOW_FACTOR * HALF_MS_PER_TICK_SLOW, "slow speed must match GAME_CLOCK_SLOW_FACTOR");

//Only the SysTick interrupt changes remainingHalfMs after init. Both are single 32-bit
//values, so reads and writes are atomic on the Cortex-M4 and need no interrupt masking.
static volatile uint32_t remainingHalfMs = 0;
static volatile uint32_t halfMsPerTick = HALF_MS_PER_TICK_NORMAL;

HAL_StatusTypeDef gameClockInit(uint32_t lengthMs) {
    if (lengthMs > UINT32_MAX / HALF_MS_PER_MS) {
        return HAL_ERROR;
    }

    halfMsPerTick = HALF_MS_PER_TICK_NORMAL;
    remainingHalfMs = lengthMs * HALF_MS_PER_MS;
    return HAL_OK;
}

void gameClockSetSlow(bool slow) {
    halfMsPerTick = slow ? HALF_MS_PER_TICK_SLOW : HALF_MS_PER_TICK_NORMAL;
}

uint32_t gameClockRemainingMs(void) {
    //round up so the clock only reads 0 once it has fully run out
    return (remainingHalfMs + HALF_MS_PER_MS - 1) / HALF_MS_PER_MS;
}

void HAL_SYSTICK_Callback(void) {
    //runs every 1 ms from SysTick_Handler; keep it short
    uint32_t remaining = remainingHalfMs;
    uint32_t step = halfMsPerTick;
    remainingHalfMs = (remaining > step) ? remaining - step : 0;
}
