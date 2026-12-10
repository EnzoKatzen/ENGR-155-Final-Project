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


SPI_HandleTypeDef __SPI3_HANDLE = {};

#define SPI3_SCK_PIN GPIO_PIN_3
#define SPI3_MOSI_PIN GPIO_PIN_5
#define SPI3_CS_GPIO GPIOB
#define SPI3_CS_PIN GPIO_PIN_4
// The Output FPGA samples SPI with its 24 MHz clock and needs SCK <= 3 MHz:
// 80 MHz / 32 = 2.5 MHz (the next step, / 16 = 5 MHz, is too fast)
#define SPI3_BAUD_PRESCALER SPI_BAUDRATEPRESCALER_32
// Longest write is one image (2048 bytes, ~6.6 ms at 2.5 MHz); this only catches a stuck peripheral
#define SPI3_WRITE_TIMEOUT_MS 50

HAL_StatusTypeDef SPI3_init(void) {
    // chip select idles high (no message); set the level before the pin becomes an output
    HAL_GPIO_WritePin(SPI3_CS_GPIO, SPI3_CS_PIN, GPIO_PIN_SET);
    GPIO_InitTypeDef csConfig = {
        .Pin = SPI3_CS_PIN,
        .Mode = GPIO_MODE_OUTPUT_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_HIGH
    };
    HAL_GPIO_Init(SPI3_CS_GPIO, &csConfig);

    GPIO_InitTypeDef busConfig = {
        // PB3 as SPI3_SCK, PB5 as SPI3_MOSI; no MISO, the Output FPGA never answers
        .Pin = SPI3_SCK_PIN | SPI3_MOSI_PIN,
        .Mode = GPIO_MODE_AF_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_HIGH,
        .Alternate = GPIO_AF6_SPI3
    };
    HAL_GPIO_Init(GPIOB, &busConfig);

    SPI_HandleTypeDef handle = {
        .Instance = SPI3,
        .Init = {
            .Mode = SPI_MODE_MASTER,
            .Direction = SPI_DIRECTION_2LINES,
            .DataSize = SPI_DATASIZE_8BIT,
            .CLKPolarity = SPI_POLARITY_LOW,   // mode 0
            .CLKPhase = SPI_PHASE_1EDGE,
            .NSS = SPI_NSS_SOFT,               // chip select is driven by hand on PB4
            .BaudRatePrescaler = SPI3_BAUD_PRESCALER,
            .FirstBit = SPI_FIRSTBIT_MSB,
            .TIMode = SPI_TIMODE_DISABLE,
            .CRCCalculation = SPI_CRCCALCULATION_DISABLE,
            .NSSPMode = SPI_NSS_PULSE_DISABLE
        }
    };
    if (HAL_SPI_Init(&handle) != HAL_OK) {
        return HAL_ERROR;
    }

    __SPI3_HANDLE = handle;
    return HAL_OK;
}

HAL_StatusTypeDef SPI3_teardown(void) {
    if (HAL_SPI_DeInit(&__SPI3_HANDLE) != HAL_OK) {
        return HAL_ERROR;
    }

    HAL_GPIO_DeInit(GPIOB, SPI3_SCK_PIN | SPI3_MOSI_PIN | SPI3_CS_PIN);
    return HAL_OK;
}

void SPI3_beginMessage(void) {
    HAL_GPIO_WritePin(SPI3_CS_GPIO, SPI3_CS_PIN, GPIO_PIN_RESET);
}

HAL_StatusTypeDef SPI3_write(const uint8_t *data, uint16_t length) {
    // the HAL only reads the buffer, so passing flash (const) data is safe despite the cast
    return HAL_SPI_Transmit(&__SPI3_HANDLE, (uint8_t *) data, length, SPI3_WRITE_TIMEOUT_MS);
}

void SPI3_endMessage(void) {
    HAL_GPIO_WritePin(SPI3_CS_GPIO, SPI3_CS_PIN, GPIO_PIN_SET);
}
