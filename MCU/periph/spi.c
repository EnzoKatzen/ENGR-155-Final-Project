#include "periph/spi.h"
#include "main.h" // curInputs, input numbers, inputTestFunction

SPI_HandleTypeDef __SPI1_HANDLE = {};
static uint8_t _SPI1_rx[3];
volatile uint32_t SPI1_data = 0; // the data that was received from SPI
volatile bool SPI1_data_arrived = false; // flag that indicates if new data has arrived from FPGA debouncer
volatile bool SPI1_link_lost = false; // set if SPI1 could not be restarted after an error

#define SPI1_NSS_GPIO GPIOA
#define SPI1_NSS_PIN GPIO_PIN_4
// Cap on how long SPI1rearm() waits for the FPGA to release NSS: about 0.2-0.3 ms at 80 MHz,
// well over one 18-bit message (~20 us) and under the 1 ms between messages
#define NSS_RELEASE_MAX_POLLS 1000

HAL_StatusTypeDef SPI1_init(void) { 
    GPIO_InitTypeDef gpio_config = {
        // PA4 as SPI1_NSS
        // PA5 as SPI1_SCK
        // PA12 as SPI1_MOSI
        .Pin = GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_12,
        .Mode = GPIO_MODE_AF_PP,
        .Speed = GPIO_SPEED_FREQ_VERY_HIGH,
        .Pull = GPIO_NOPULL,
        .Alternate = GPIO_AF5_SPI1
    };
    HAL_GPIO_Init(GPIOA, &gpio_config);

    SPI_HandleTypeDef handle = {
        .Instance = SPI1,
        .Init = {
            .Mode = SPI_MODE_SLAVE,
            .Direction = SPI_DIRECTION_2LINES_RXONLY,
            .DataSize = SPI_DATASIZE_6BIT,
            .CLKPolarity = SPI_POLARITY_LOW,
            .CLKPhase = SPI_PHASE_1EDGE,
            .NSS = SPI_NSS_HARD_INPUT,
            .NSSPMode = SPI_NSS_PULSE_DISABLE,
            .FirstBit = SPI_FIRSTBIT_MSB
        }
    };
    if (HAL_SPI_Init(&handle) != HAL_OK) {
        return HAL_ERROR;
    }

    HAL_NVIC_SetPriority(SPI1_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(SPI1_IRQn);

    __SPI1_HANDLE = handle;

    SPI1_data_arrived = false;
    return HAL_OK;
}

HAL_StatusTypeDef SPI1_teardown(void) {
    HAL_NVIC_DisableIRQ(SPI1_IRQn);

    if (HAL_SPI_DeInit(&__SPI1_HANDLE) != HAL_OK) {
        return HAL_ERROR;
    }

    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_12);
    return HAL_OK;
}

HAL_StatusTypeDef SPI1_arm(void) {
    // this function "arms" the SPI1 peripheral such that the next time the master sends data, an interrupt is fired
    // you must call this after every SPI transaction
    return HAL_SPI_Receive_IT(&__SPI1_HANDLE, _SPI1_rx, 3);
}

void SPI1_IRQHandler(void) {
    HAL_SPI_IRQHandler(&__SPI1_HANDLE);
}

// Copies the latest Input FPGA message (SPI1_data) into curInputs, bit i -> curInputs[i].
// Returns the input number (= curInputs index) of the highest input that changed, or NO_INPUT if none did.

static int SPI1interrupt(void) {
    // read once: the SPI1 interrupt can replace SPI1_data at any time
    uint32_t data = SPI1_data;
    int lastChanged = NO_INPUT;

    // bit i of the message is input i; message bits 17..0 are
    // wires[3:0], switches[4:0], buttons[5:0], dialH, dialM, cardReader
    for (int i = 0; i < NUM_SPI_INPUTS; ++i) {
        int value = (data >> i) & 1u;
        if (curInputs[i] != value) {
            curInputs[i] = value;
            lastChanged = i;
        }
    }

    return lastChanged;
}

// Restarts SPI1 after an error (such as an overrun) stopped it partway through a message.
// Resetting the peripheral throws away any partial frames, and waiting for NSS to go high
// before re-enabling it makes the next message start on a frame boundary instead of being
// read out of step for every message after.
static void SPI1rearm(void) {
    __HAL_RCC_SPI1_FORCE_RESET();
    __HAL_RCC_SPI1_RELEASE_RESET();

    // the cap only stops a stuck-low NSS from hanging this interrupt
    for (uint32_t polls = 0;
         polls < NSS_RELEASE_MAX_POLLS && HAL_GPIO_ReadPin(SPI1_NSS_GPIO, SPI1_NSS_PIN) == GPIO_PIN_RESET;
         ++polls) {
    }

    if (HAL_SPI_Init(&__SPI1_HANDLE) != HAL_OK || SPI1_arm() != HAL_OK) {
        SPI1_link_lost = true;
    }
}



void HAL_SPI_RxCpltCallback(SPI_HandleTypeDef* handle) {
    // invoked by the HAL whenever SPI receives something
    // all SPI buses share the same callback, so we need to check which SPI handle fired
    if (handle->Instance == SPI1) {
        SPI1_data =
            ((uint32_t) (_SPI1_rx[0] & 0b111111) << 12)
            | ((uint32_t) (_SPI1_rx[1] & 0b111111) << 6)
            | ((uint32_t) (_SPI1_rx[2] & 0b111111));
        SPI1_data_arrived = true;
        inputTestFunction(SPI1interrupt());
        //checkInput(SPI1interrupt()); TODO WHEN IMPLEMENTED
        SPI1rearm();
    }
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef* handle) {
    // invoked by the HAL when a transfer fails (overrun, mode fault, frame error); the HAL has
    // already stopped the receive, so SPI1 stays deaf unless it is re-armed here
    if (handle->Instance == SPI1) {
        SPI1rearm();
    }
}
