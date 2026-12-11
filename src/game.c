#include "game.h"

// game state variables
static struct {
  uint8_t mistakes;
} _game_state;

// components
static Accelerometer_HandleTypeDef _game_imu = {
  .bus = &__I2C1_HANDLE,
  .address = 0x4C,
  .config = {
    .sample_rate = 0, // update at 120 Hz
    .tilt_debounce = 7 // 8 samples in a row must match
  }
};

// submodules
static TiltModule_HandleTypeDef _game_tilt_module = {
  .tilt_danger = 0.0f,
  .strike = {
    .cooldown = 0,
    .pending = false
  }
};

// game logic functions
static void _game_init(void) {
  // accelerometer initialization
  _game_imu.config.active_mode = false;
  accel_write_mode(&_game_imu);
  accel_write_config(&_game_imu);
  _game_imu.config.active_mode = true;
  accel_write_mode(&_game_imu);

  // tilt module initialization
  _game_tilt_module.last_tick = timer_read();

  // game state initialization
  _game_state.mistakes = 0;
}

static void _game_tick(void) {
  // update sensors
  accel_read_data(&_game_imu);

  // update submodules
  tilt_module_update(&_game_tilt_module, &_game_imu);

  // game loop logic
  if (_game_tilt_module.strike.pending) {
    _game_tilt_module.strike.pending = false;
  }
}

void game_start(void) {
  _game_init();

  while (true) {
    _game_tick();
    HAL_Delay(25);
  }
}