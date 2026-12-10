#pragma once

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "uthash/uthash.h"
#include "modules/gameClock.h"

#define NUM_INPUTS 21
#define NUM_SPI_INPUTS 18
#define NUM_MODULES 5


// Input numbers start at 0; NO_INPUT means no input changed
#define NO_INPUT -1

// Builds every module's state lookup tables. Call once before checkInput().
void initModuleLogic(void);

// Checks the new value for one input and advances the
// state of the module that input belongs to. NO_INPUT is ignored.
void checkInput(int inputNum);

// Current value of each input; index = input number (SPI bit i is input i)
// Card Reader, dialM, dialH, buttons[0-5], switches[0-4], wires[0-3], Load Cell, Accelerometer, Check Time
extern volatile int curInputs[NUM_INPUTS];
extern const int startingInputs[NUM_INPUTS];

// Outputs updated by checkInput()
extern volatile int numDefused;
extern volatile int defusedModules[NUM_MODULES];
extern volatile int numMistakes;
// Adds one mistake. Safe from the main loop as well as interrupts: checkInput() runs in the SPI
// and ADC interrupts, so a plain ++numMistakes in the main loop could lose a count.
void addMistake(void);
// Sets one input and checks it, with interrupts masked; for inputs set from the main loop
void changeInput(int inputNum, int value);
extern volatile int cardTimer;
