#include "main.h"

static void _error_handler(void) {
  // unrecoverable error, loop here indefinitely
  __disable_irq();
  while (true);
}

int main(void) {
  // HAL and interrupt initialization
  HAL_Init();
  __enable_irq();

  // peripheral initialization
  if (sysclk_config() != HAL_OK) _error_handler();
  print_config();
  if (
    TIM2_init() != HAL_OK
    || TIM1_init() != HAL_OK
    || timer_start() != HAL_OK) _error_handler();
  // if (I2C1_init() != HAL_OK) _error_handler();
  // if (SPI1_init() != HAL_OK) _error_handler();
  if (UART2_init() != HAL_OK) _error_handler();
  // if (ADC1_init() != HAL_OK) _error_handler();

  // start the game
  // game_start();

  HD44780 display = {
    .rs_gpio = GPIOA, .rs_pin = GPIO_PIN_1,
    .rw_gpio = GPIOA, .rw_pin = GPIO_PIN_3,
    .en_gpio = GPIOA, .en_pin = GPIO_PIN_7,
    .d4_gpio = GPIOA, .d4_pin = GPIO_PIN_8,
    .d5_gpio = GPIOB, .d5_pin = GPIO_PIN_0,
    .d6_gpio = GPIOB, .d6_pin = GPIO_PIN_1,
    .d7_gpio = GPIOB, .d7_pin = GPIO_PIN_6,
  };
  HD44780_init(&display);

  uint8_t counter = 100;
  while (true) {
    uint8_t minutes = counter / 60;
    uint8_t seconds = counter % 60;

    char display_str[40];
    snprintf(display_str, sizeof(display_str), "Time left: %d:%02d", minutes, seconds);
    HD44780_clear(&display);
    HD44780_put_str(&display, display_str);

    if (counter == 0) break;

    counter--;
    HAL_Delay(1000);
  }

  HAL_Delay(1000);
  HD44780_clear(&display);
  HD44780_put_str(&display, "UH OH! UH OH!\nUH OH! UH OH!");

  return 0;
}