#pragma once

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "stm32l4xx_hal.h"
#include "modules/gameClock.h"

#define NUM_INPUTS 21
#define NUM_SPI_INPUTS 18
#define NUM_MODULES 5


// The Input FPGA's inputs (SPI bits, input numbers 0 to NUM_SPI_INPUTS - 1) are active low:
// 0 while a button is pressed (switch on, wire connected...), 1 when idle
#define INPUT_ACTIVE 0
#define INPUT_IDLE 1

// Load cell input (input 18, set by adc.c): which weight window the reading is in
#define LOAD_CELL_EMPTY 0
#define LOAD_CELL_PRESSED 1    // normal weight
#define LOAD_CELL_OVERWEIGHT 2

// Check time input (input 20): 0, except during the checkInput() call made when a module's
// timed wait runs out (see updateCheckTime())
#define CHECK_TIME_IDLE 0
#define CHECK_TIME_DUE 1

// Input numbers start at 0; NO_INPUT means no input changed
#define NO_INPUT -1

// Builds every module's state lookup tables and resets every module to its first state. Call
// before checkInput() can run. HAL_ERROR if a table is broken (no room, missing state, bad next state).
HAL_StatusTypeDef initModuleLogic(void);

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
// Game-clock time left (ms) at which the running timed wait ends; negative when none is running
extern volatile int cardTimer;
// Call from the main loop: when the timed wait has run out, sends the check-time input to its module
void updateCheckTime(void);
