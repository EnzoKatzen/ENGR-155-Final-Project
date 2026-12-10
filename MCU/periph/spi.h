#pragma once

#include "stdlib.h"
#include "stdbool.h"

#include "stm32l4xx_hal.h"

extern SPI_HandleTypeDef __SPI1_HANDLE;
extern volatile uint32_t SPI1_data;
extern volatile bool SPI1_data_arrived;
extern volatile bool SPI1_link_lost; // SPI1 failed to restart after an error: no more inputs will arrive

HAL_StatusTypeDef SPI1_init(void);
HAL_StatusTypeDef SPI1_teardown(void);
HAL_StatusTypeDef SPI1_arm(void);

// SPI3: master to the Output FPGA (write-only). PB3 SCK, PB5 MOSI, PB4 chip select (plain GPIO).
// A message is SPI3_beginMessage(), one or more SPI3_write() calls, then SPI3_endMessage().
// Call these from the main loop only, never from an interrupt.
extern SPI_HandleTypeDef __SPI3_HANDLE;

HAL_StatusTypeDef SPI3_init(void);
HAL_StatusTypeDef SPI3_teardown(void);
void SPI3_beginMessage(void);                                   // chip select low
HAL_StatusTypeDef SPI3_write(const uint8_t *data, uint16_t length); // returns once the last bit is out
void SPI3_endMessage(void);                                     // chip select high
