#include "periph/adc.h"
#include "main.h" // curInputs, LOAD_CELL_ states, checkInput

#define LOAD_CELL_INPUT_NUM NUM_SPI_INPUTS // first input after the SPI inputs (18)
#define UNWEIGHTED_BOTTOM 0 // (0V / 3.3V) * 4095 = 0
#define WINDOW_BOTTOM 3115 // (2.51V / 3.3V) * 4095 ~ 3115
#define WINDOW_TOP 3450 // (2.78V / 3.3V) * 4095 ~ 3450
#define OVERWEIGHTED_TOP 4095 // (3.3V / 3.3V) * 4095 = 4095

#define WINDOW_HYSTERESIS 40 // ~32 mV: a reading sitting on a threshold can't flicker between states

ADC_HandleTypeDef __ADC1_HANDLE = {};

HAL_StatusTypeDef ADC1_init(void) {
    curInputs[LOAD_CELL_INPUT_NUM] = LOAD_CELL_EMPTY;
    GPIO_InitTypeDef gpio_config = {
        // PA0 as ADC1 channel 5
        .Pin = GPIO_PIN_0,
        .Mode = GPIO_MODE_ANALOG_ADC_CONTROL,
        .Pull = GPIO_NOPULL 
    };
    HAL_GPIO_Init(GPIOA, &gpio_config);

    ADC_HandleTypeDef handle = {
        .Instance = ADC1,
        .Init = {
            .ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV2,
            .Resolution = ADC_RESOLUTION_12B,
            .DataAlign = ADC_DATAALIGN_RIGHT,
            .ScanConvMode = ADC_SCAN_DISABLE,
            .ContinuousConvMode = ENABLE,
            .DiscontinuousConvMode = DISABLE,
            .EOCSelection = ADC_EOC_SINGLE_CONV,
            .LowPowerAutoWait = DISABLE,
            .ExternalTrigConv = ADC_SOFTWARE_START,
            .ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE,
            .DMAContinuousRequests = DISABLE,
            .Overrun = ADC_OVR_DATA_OVERWRITTEN,
            .OversamplingMode = DISABLE
        }
    };
    if (
        HAL_ADC_Init(&handle) != HAL_OK
        || HAL_ADCEx_Calibration_Start(&handle, ADC_SINGLE_ENDED) != HAL_OK
    ) {
        return HAL_ERROR;
    }

    ADC_ChannelConfTypeDef channel_config = {
        .Channel = ADC_CHANNEL_5,
        .Rank = ADC_REGULAR_RANK_1,
        .SamplingTime = ADC_SAMPLETIME_47CYCLES_5,
        .SingleDiff = ADC_SINGLE_ENDED,
        .OffsetNumber = ADC_OFFSET_NONE,
        .Offset = 0
    };
    if (HAL_ADC_ConfigChannel(&handle, &channel_config) != HAL_OK) {
        return HAL_ERROR;
    }

    //initialize with the unweighted values
    ADC_AnalogWDGConfTypeDef watchdog_config = {
        .WatchdogNumber = ADC_ANALOGWATCHDOG_1,
        .WatchdogMode = ADC_ANALOGWATCHDOG_SINGLE_REG,
        .Channel = ADC_CHANNEL_5,
        .ITMode = DISABLE,
        .LowThreshold = UNWEIGHTED_BOTTOM,
        .HighThreshold = WINDOW_BOTTOM
    };
    if (HAL_ADC_AnalogWDGConfig(&handle, &watchdog_config) != HAL_OK) {
        return HAL_ERROR;
    }

    HAL_NVIC_SetPriority(ADC1_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(ADC1_IRQn);

    if (HAL_ADC_Start(&handle) != HAL_OK) {
        return HAL_ERROR;
    }

    __ADC1_HANDLE = handle;
    return HAL_OK;
}

HAL_StatusTypeDef ADC1_teardown(void) {
    HAL_NVIC_DisableIRQ(ADC1_IRQn);

    if (HAL_ADC_DeInit(&__ADC1_HANDLE) != HAL_OK) {
        return HAL_ERROR;
    }

    return HAL_OK;
}

void ADC1_arm(void) {
    // make ADC1 fire one interrupt the next time it goes out of range, must be re-armed after each use
    __HAL_ADC_ENABLE_IT(&__ADC1_HANDLE, ADC_IT_AWD1);
}

void ADC1_IRQHandler(void) {
    HAL_ADC_IRQHandler(&__ADC1_HANDLE);
}


// Watchdog window for each state (index = LOAD_CELL_EMPTY / PRESSED / OVERWEIGHT): leaving it means the state changed
static const uint32_t windowLow[]  = {UNWEIGHTED_BOTTOM, WINDOW_BOTTOM - WINDOW_HYSTERESIS, WINDOW_TOP - WINDOW_HYSTERESIS};
static const uint32_t windowHigh[] = {WINDOW_BOTTOM,     WINDOW_TOP,                        OVERWEIGHTED_TOP};

// Thresholds can only change while no conversion is running, so stop, apply, restart
static HAL_StatusTypeDef setLoadCellWindow(int state) {
    ADC_AnalogWDGConfTypeDef watchdogConfig = {
        .WatchdogNumber = ADC_ANALOGWATCHDOG_1,
        .WatchdogMode = ADC_ANALOGWATCHDOG_SINGLE_REG,
        .Channel = ADC_CHANNEL_5,
        .ITMode = DISABLE,
        .LowThreshold = windowLow[state],
        .HighThreshold = windowHigh[state]
    };
    if (HAL_ADC_Stop(&__ADC1_HANDLE) != HAL_OK
        || HAL_ADC_AnalogWDGConfig(&__ADC1_HANDLE, &watchdogConfig) != HAL_OK
        || HAL_ADC_Start(&__ADC1_HANDLE) != HAL_OK) return HAL_ERROR;
    return HAL_OK;
}

void HAL_ADC_LevelOutOfWindowCallback(ADC_HandleTypeDef* handle) {
	int oldState = curInputs[LOAD_CELL_INPUT_NUM];
	int newState;
    if (handle->Instance == ADC1) {
        __HAL_ADC_DISABLE_IT(handle, ADC_IT_AWD1);
        // this runs once whenever the ADC goes out of range
		
		uint32_t curLoad = HAL_ADC_GetValue(&__ADC1_HANDLE);

        if(curLoad > WINDOW_TOP){
            newState = LOAD_CELL_OVERWEIGHT;
            gameClockSetSlow(false);
		}else if(curLoad > WINDOW_BOTTOM){
            newState = LOAD_CELL_PRESSED;
            gameClockSetSlow(true);
		}else{
			newState = LOAD_CELL_EMPTY;
            gameClockSetSlow(false);
		}

		if(newState != oldState){
		    curInputs[LOAD_CELL_INPUT_NUM] = newState;
			setLoadCellWindow(newState);	
			checkInput(LOAD_CELL_INPUT_NUM);
		}
    	ADC1_arm();

    }
}

int ADC_GetWeight(void) {
	return (int16_t)((176632L * ((int32_t)HAL_ADC_GetValue(&__ADC1_HANDLE)) - 543543419L) >> 16);
}