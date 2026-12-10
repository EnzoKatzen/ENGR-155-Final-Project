#pragma once

#include "stdlib.h"
#include "stdbool.h"

#include "stm32l4xx_hal.h"
#include "components/HD44780.h"

// The 20x2 character LCD (HD44780) and the text shown on it

// LCD wiring; pass &lcd to HD44780_init() once, after sysclk_config()
extern const HD44780 lcd;

// Replaces both LCD lines: line1 on the top row, line2 on the bottom, each padded with spaces
// to the full width (longer text is cut off). Takes a few ms: don't call from an interrupt.
void writeHD(const char *line1, const char *line2);

// Bottom-row text during the game: weight in grams, then the time left (m:ss.f)
// char *timeAndWeight(void);
