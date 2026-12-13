#include "periph/adc.h"
#include "main.h" // curInputs, LOAD_CELL_ states, checkInput

#define LOAD_CELL_INPUT_NUM NUM_SPI_INPUTS // first input after the SPI inputs (18)

#define ADC_MIN_COUNTS 0
#define ADC_MAX_COUNTS 4095                  // 12-bit
#define ADC_REFERENCE_MICROVOLTS 3300000     // 3.3 V full scale
#define LOAD_CELL_MICROVOLTS_PER_GRAM 299    // 2.99e-4 V per gram, measured

// Thresholds are grams above the empty-plate reading taken at startup (the tare), so a
// drifting zero moves them with it
#define LOAD_CELL_PRESS_GRAMS 50
#define LOAD_CELL_OVERWEIGHT_GRAMS 200
#define LOAD_CELL_HYSTERESIS_GRAMS 25        // a reading sitting on a threshold can't flicker between states

// The plate must be empty when ADC1_init() runs
#define TARE_SAMPLES 64
#define TARE_SAMPLE_INTERVAL_MS 1            // spread the tare over ~64 ms to average out noise
#define TARE_POLL_TIMEOUT_MS 10

ADC_HandleTypeDef __ADC1_HANDLE = {};

static uint32_t tareCounts = 0;
static uint32_t pressedCounts = ADC_MAX_COUNTS;    // above this = pressed
static uint32_t overweightCounts = ADC_MAX_COUNTS; // above this = overweight

// Watchdog window for each state (index = LOAD_CELL_EMPTY / PRESSED / OVERWEIGHT): leaving it means the state changed
static uint32_t windowLow[]  = {ADC_MIN_COUNTS, ADC_MIN_COUNTS, ADC_MIN_COUNTS};
static uint32_t windowHigh[] = {ADC_MAX_COUNTS, ADC_MAX_COUNTS, ADC_MAX_COUNTS};

static uint32_t gramsToCounts(uint32_t grams) {
    uint64_t microvolts = (uint64_t) grams * LOAD_CELL_MICROVOLTS_PER_GRAM;
    return (uint32_t) ((microvolts * ADC_MAX_COUNTS + ADC_REFERENCE_MICROVOLTS / 2) / ADC_REFERENCE_MICROVOLTS);
}

static uint32_t clampToAdc(uint32_t counts) {
    return (counts > ADC_MAX_COUNTS) ? ADC_MAX_COUNTS : counts;
}

// Averages the empty plate, then sets every threshold relative to it
static HAL_StatusTypeDef tareLoadCell(ADC_HandleTypeDef *handle) {
    if (HAL_ADC_Start(handle) != HAL_OK) {
        return HAL_ERROR;
    }
    uint32_t sum = 0;
    for (int sample = 0; sample < TARE_SAMPLES; ++sample) {
        if (HAL_ADC_PollForConversion(handle, TARE_POLL_TIMEOUT_MS) != HAL_OK) {
            HAL_ADC_Stop(handle);
            return HAL_ERROR;
        }
        sum += HAL_ADC_GetValue(handle);
        HAL_Delay(TARE_SAMPLE_INTERVAL_MS);
    }
    if (HAL_ADC_Stop(handle) != HAL_OK) {
        return HAL_ERROR;
    }

    tareCounts = (sum + TARE_SAMPLES / 2) / TARE_SAMPLES;
    pressedCounts = clampToAdc(tareCounts + gramsToCounts(LOAD_CELL_PRESS_GRAMS));
    overweightCounts = clampToAdc(tareCounts + gramsToCounts(LOAD_CELL_OVERWEIGHT_GRAMS));
    uint32_t hysteresisCounts = gramsToCounts(LOAD_CELL_HYSTERESIS_GRAMS);

    windowLow[LOAD_CELL_EMPTY] = ADC_MIN_COUNTS;
    windowHigh[LOAD_CELL_EMPTY] = pressedCounts;
    windowLow[LOAD_CELL_PRESSED] = pressedCounts - hysteresisCounts;
    windowHigh[LOAD_CELL_PRESSED] = overweightCounts;
    windowLow[LOAD_CELL_OVERWEIGHT] = overweightCounts - hysteresisCounts;
    windowHigh[LOAD_CELL_OVERWEIGHT] = ADC_MAX_COUNTS;
    return HAL_OK;
}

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
            // Each result is the average of 256 conversions (sum >> 8, still 0-4095). Without it the
            // watchdog checks every single noisy conversion, so one spike counted as a press.
            .OversamplingMode = ENABLE,
            .Oversampling = {
                .Ratio = ADC_OVERSAMPLING_RATIO_256,
                .RightBitShift = ADC_RIGHTBITSHIFT_8,
                .TriggeredMode = ADC_TRIGGEREDMODE_SINGLE_TRIGGER,
                .OversamplingStopReset = ADC_REGOVERSAMPLING_CONTINUED_MODE
            }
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
    if (HAL_ADC_ConfigChannel(&handle, &channel_config) != HAL_OK
        || tareLoadCell(&handle) != HAL_OK) {
        return HAL_ERROR;
    }

    //initialize with the unweighted values
    ADC_AnalogWDGConfTypeDef watchdog_config = {
        .WatchdogNumber = ADC_ANALOGWATCHDOG_1,
        .WatchdogMode = ADC_ANALOGWATCHDOG_SINGLE_REG,
        .Channel = ADC_CHANNEL_5,
        .ITMode = DISABLE,
        .LowThreshold = windowLow[LOAD_CELL_EMPTY],
        .HighThreshold = windowHigh[LOAD_CELL_EMPTY]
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

        if(curLoad > overweightCounts){
            newState = LOAD_CELL_OVERWEIGHT;
            gameClockSetSlow(false);
		}else if(curLoad > pressedCounts){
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

// Grams above the tare (negative if the plate reads lighter than at startup)
int ADC_GetWeight(void) {
    int64_t countsAboveTare = (int64_t) HAL_ADC_GetValue(&__ADC1_HANDLE) - (int64_t) tareCounts;
    return (int) (countsAboveTare * ADC_REFERENCE_MICROVOLTS / ((int64_t) ADC_MAX_COUNTS * LOAD_CELL_MICROVOLTS_PER_GRAM));
}
