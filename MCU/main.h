#pragma once

#include "stdlib.h"
#include "stdbool.h"

#include "stm32l4xx_hal.h"
#include "periph/sys.h"
#include "periph/tim.h"
#include "periph/i2c.h"
#include "periph/spi.h"
#include "periph/adc.h"

#include "components/HD44780.h"
#include "modules/LCDArray.h"
#include "modules/gameClock.h"
#include "modules/tilt.h"
#include "modules/outputFPGA.h"
#include "LUTs.h"

extern volatile bool startGame;

#define MODE_PIN_GPIO GPIOA
#define MODE_PIN GPIO_PIN_2
#define SPI_RESET_PIN_GPIO GPIOA
#define SPI_RESET_PIN GPIO_PIN_6

// void inputTestFunction(int inputChanged); // TEST ONLY

int main(void);
