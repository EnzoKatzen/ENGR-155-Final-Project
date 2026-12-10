#pragma once

#include "stdlib.h"
#include "stdbool.h"
#include "stdio.h"
#include "math.h"
#include "LUTs.h"


#include "stm32l4xx_hal.h"
#include "periph/tim.h"

#include "components/accel.h"

typedef struct {
  uint64_t last_tick;

  float tilt_danger;

  struct {
    uint32_t cooldown;
    bool pending;
  } strike;
} TiltModule_HandleTypeDef;

void tilt_module_update(TiltModule_HandleTypeDef* module, Accelerometer_HandleTypeDef* const imu);

// Main loop calls updateTilt() this often
#define TILT_POLL_INTERVAL_MS 20

// Sets up the accelerometer for tilt sensing. Call after I2C1_init() and timer_start(). If the
// accelerometer doesn't answer, tilt stays off (updateTilt() does nothing) and this returns
// HAL_ERROR; the rest of the game still runs, just with no tilt mistakes.
HAL_StatusTypeDef initializeTilt(void);

// Reads the accelerometer and updates the tilt meter; a strike adds a mistake.
void updateTilt(void);
