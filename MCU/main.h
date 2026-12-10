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
#include "modules/gameClock.h"
#include "modules/tilt.h"

#include "LUTs.h"

extern const HD44780 lcd;
extern volatile bool startGame;

// Replaces both LCD lines: line1 on the top row, line2 on the bottom, each padded with spaces
// to the full width (longer text is cut off). Takes a few ms: don't call from an interrupt.
void writeHD(const char *line1, const char *line2);

#define MODE_PIN_GPIO GPIOA
#define MODE_PIN GPIO_PIN_2

void inputTestFunction(int inputChanged);

int main(void);
