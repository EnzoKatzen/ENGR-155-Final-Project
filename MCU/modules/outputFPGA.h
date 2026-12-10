#pragma once

#include "stdlib.h"
#include "stdbool.h"

#include "stm32l4xx_hal.h"

// The Output FPGA: OLED images and the mistake LEDs, sent over SPI3 (call SPI3_init() first).
// Every function blocks until its messages are sent and must only be called from the main
// loop, never from an interrupt. All return HAL_OK, or the first SPI3 error.
//
// The FPGA holds 64 images, so the sets take turns in them:
//   startingAnimation  loaded at startup, then overwritten by the states
//   states 0-31        slots 0-31 for the game (slot = state number)
//   winning / losing   overwrite everything at the end of the game
// Animations start at slot 32 and wrap, so the first 32 frames of an animation never
// overwrite a state image that may still be on screen.

// Lights one LED per mistake (0-3; more than 3 lights all three)
HAL_StatusTypeDef mistakeLEDs(int mistakes);

// Uploads the starting animation (~7 ms per frame); nothing is shown until it is played
HAL_StatusTypeDef startingAnimationLoad(void);
// Plays the loaded starting animation once, framesPerSecond frames each second
HAL_StatusTypeDef startingAnimationPlay(uint32_t framesPerSecond);

// Uploads the 32 defused-state images (~0.25 s); overwrites the starting animation
HAL_StatusTypeDef loadStates(void);
// Shows the state image for defused, one flag per module (1 = defused), e.g. defusedModules
HAL_StatusTypeDef selectState(const volatile int *defused);

// Upload the end animation and play it while uploading, one frame each 1/framesPerSecond
// (at most ~140 frames/s while uploading: each frame takes ~7 ms to send). 0 = upload only.
HAL_StatusTypeDef winningAnimationLoad(uint32_t framesPerSecond);
HAL_StatusTypeDef losingAnimationLoad(uint32_t framesPerSecond);
// Play the end animation again; HAL_ERROR if it isn't the one loaded
HAL_StatusTypeDef winningAnimationPlay(uint32_t framesPerSecond);
HAL_StatusTypeDef losingAnimationPlay(uint32_t framesPerSecond);
