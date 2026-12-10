#include "modules/tilt.h"
#include "periph/i2c.h" // __I2C1_HANDLE
#include "main.h"       // addMistake, startGame

const float TILT_DANGER_MAX = 100.0f;
const float TILT_DANGER_THRESHOLD_DEGREES = 50.0f;
const float TILT_DANGER_INCREASE_FACTOR = 0.005f;
const float TILT_DANGER_DECREASE_FACTOR = 0.05f;
const uint32_t TILT_STRIKE_COOLDOWN = 10000; // ms: a held tilt costs at most one mistake per 10 s

void tilt_module_update(TiltModule_HandleTypeDef* module, Accelerometer_HandleTypeDef* const imu) {
  // calculate time elapsed
  uint64_t now_tick = timer_read();
  uint64_t delta_ms = timer_delta(module->last_tick, now_tick) / 1000;
  if (delta_ms > 1000) delta_ms = 1000; // clamp at 1000ms

  // calculate tilt deviation from threshold
  float abs_roll = fabsf(atan2f(imu->data.accel.x, imu->data.accel.z) * (180.0f / M_PI));
  float abs_pitch = fabsf(atan2f(imu->data.accel.y, imu->data.accel.z) * (180.0f / M_PI));
  float roll_dev = fmaxf(abs_roll - TILT_DANGER_THRESHOLD_DEGREES, 0.0f);
  float pitch_dev = fmaxf(abs_pitch - TILT_DANGER_THRESHOLD_DEGREES, 0.0f);
  float total_dev = hypotf(roll_dev, pitch_dev);

  // update tilt danger
  float punishment = (TILT_DANGER_INCREASE_FACTOR * total_dev - TILT_DANGER_DECREASE_FACTOR) * (float) delta_ms;
  module->tilt_danger += punishment;

  if (module->strike.cooldown < delta_ms) {
    module->strike.cooldown = 0;
  }
  else {
    module->strike.cooldown -= (uint32_t) delta_ms;
  }

  if (module->tilt_danger < 0.0f) {
    module->tilt_danger = 0.0f;
  }
  else if (module->tilt_danger > TILT_DANGER_MAX) {
    module->tilt_danger = TILT_DANGER_MAX;

    if ((module->strike.cooldown == 0) && startGame) {
      module->strike.pending = true;
      module->strike.cooldown = TILT_STRIKE_COOLDOWN;
    }
  }

  // update time
  module->last_tick = now_tick;
}

// Tilt: holding the box tilted too far for too long counts as a mistake (tilt_module_update()
// decides when; TILT_STRIKE_COOLDOWN spaces the strikes out)
#define ACCEL_I2C_ADDRESS 0x4C        // MMA7660 7-bit address (fixed on the chip)
#define ACCEL_SAMPLE_RATE_120HZ 0b000 // AMSR: 120 samples/s, faster than TILT_POLL_INTERVAL_MS
#define ACCEL_TILT_DEBOUNCE_OFF 0     // FILT: the tilt module does its own smoothing

static Accelerometer_HandleTypeDef accel = {
    .bus = &__I2C1_HANDLE,
    .address = ACCEL_I2C_ADDRESS,
    .config = {
        .active_mode = false,
        .sample_rate = ACCEL_SAMPLE_RATE_120HZ,
        .tilt_debounce = ACCEL_TILT_DEBOUNCE_OFF
    }
};
static TiltModule_HandleTypeDef tilt = {0};
static bool tiltEnabled = false; // false if the accelerometer didn't answer at startup

// The MMA7660 only takes configuration in standby, so: standby, configure, then go active.
HAL_StatusTypeDef initializeTilt(void) {
    tiltEnabled = false;
    accel.config.active_mode = false;
    if (accel_write_mode(&accel) != HAL_OK || accel_write_config(&accel) != HAL_OK) {
        return HAL_ERROR;
    }
    accel.config.active_mode = true;
    if (accel_write_mode(&accel) != HAL_OK) {
        return HAL_ERROR;
    }
    tilt.last_tick = timer_read(); // so the first update doesn't count the time since power-on
    tiltEnabled = true;
    return HAL_OK;
}

// A failed read, or one caught mid-update by the sensor (HAL_BUSY), is skipped and the next
// poll tries again.
void updateTilt(void) {
    if (!tiltEnabled || accel_read_data(&accel) != HAL_OK) {
        return;
    }
    tilt_module_update(&tilt, &accel);
    if (tilt.strike.pending) {
        tilt.strike.pending = false;
        changeInput(19,1); //REMOVE AS SOON AS YOU ARE DONE TESTING
        inputTestFunction(19);
        //addMistake();
    }
}
