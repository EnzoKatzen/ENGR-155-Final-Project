#include "main.h"

// // TEST ONLY: remove this function and its call in main()
// static void initializeTestPin(void) {
//     GPIO_InitTypeDef gpio_config = {
//         .Pin = MODE_PIN,
//         .Mode = GPIO_MODE_OUTPUT_PP,
//         .Pull = GPIO_NOPULL,
//         .Speed = GPIO_SPEED_FREQ_LOW
//     };
//     HAL_GPIO_WritePin(MODE_PIN_GPIO, MODE_PIN, GPIO_PIN_RESET);
//     HAL_GPIO_Init(MODE_PIN_GPIO, &gpio_config);
// }

// #define testInputNum 3 // input number (curInputs index) whose changes toggle the test pin

// // Toggles MODE_PIN whenever input testInputNum is the one that changed. Runs inside the
// // SPI1 interrupt, so it must stay short.
// void inputTestFunction(int inputChanged) {
//     if (inputChanged == testInputNum) {
//         HAL_GPIO_TogglePin(MODE_PIN_GPIO, MODE_PIN);
//     }
// }

static void initializeResetPin(void) {
    GPIO_InitTypeDef gpio_config = {
        .Pin = SPI_RESET_PIN,
        .Mode = GPIO_MODE_OUTPUT_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_LOW
    };
    HAL_GPIO_WritePin(SPI_RESET_PIN_GPIO, SPI_RESET_PIN, GPIO_PIN_SET); //reset is active low
    HAL_GPIO_Init(SPI_RESET_PIN_GPIO, &gpio_config);
}


#define SPI_RESET_PULSE_US 10
#define FPGA_CONFIGURE_WAIT_MS 100 // an iCE40 takes tens of ms to load its design from flash at power-up

// Pulses the FPGA reset low. Timed with the 1 us timer, so call it after timer_start().
static void resetSPIDevices(void) {
   uint32_t primask = __get_PRIMASK();
    __disable_irq();
    HAL_GPIO_WritePin(SPI_RESET_PIN_GPIO, SPI_RESET_PIN, GPIO_PIN_RESET); //reset is active low
    uint64_t pulseStart = timer_read();
    while (timer_delta(pulseStart, timer_read()) < SPI_RESET_PULSE_US) {
    }
    HAL_GPIO_WritePin(SPI_RESET_PIN_GPIO, SPI_RESET_PIN, GPIO_PIN_SET);
    __set_PRIMASK(primask);
}


// Mode switch position
static GPIO_PinState startState;
#define MODE_SWITCH_DEBOUNCE 50

static void initializeModePin(void) {
    GPIO_InitTypeDef gpioConfig = {
        .Pin = MODE_PIN,
        .Mode = GPIO_MODE_IT_RISING_FALLING,
        .Pull = GPIO_PULLUP,   // if the switch connects PA2 to GND; GPIO_PULLDOWN if it connects to 3.3 V
    };
    HAL_GPIO_Init(MODE_PIN_GPIO, &gpioConfig);
    HAL_NVIC_SetPriority(EXTI2_IRQn, 4, 0);   // highest priority
    //wait to activate until setup is over
}


void EXTI2_IRQHandler(void) {
    HAL_GPIO_EXTI_IRQHandler(MODE_PIN);   // clears the flag, calls the callback
}


#define RESET_TIME 5000000
void HAL_GPIO_EXTI_Callback(uint16_t pin) {
    if (pin == MODE_PIN) {
        uint32_t primask = __get_PRIMASK(); 
        __disable_irq();
        uint64_t pulseStart = timer_read();
        while (timer_delta(pulseStart, timer_read()) < MODE_SWITCH_DEBOUNCE*1000);
        if(startState == HAL_GPIO_ReadPin(MODE_PIN_GPIO, MODE_PIN)){
            __set_PRIMASK(primask);
            return;
        }
        char* resetMessage1 = "\tResetting In\t";
        char* resetMessage2 = " \t5 Seconds\t ";
        writeHD(resetMessage1, resetMessage2);
        pulseStart = timer_read();
        while (timer_delta(pulseStart, timer_read()) < RESET_TIME);
        char* resetMessage3 = " \tResetting!\t ";
        writeHD(resetMessage3, "");
        HAL_NVIC_SystemReset();
    }
}

static void _error_handler(void) {
    // unrecoverable error, loop here indefinitely
    __disable_irq();
    while (true);
}

#define GAME_LENGTH 599999 //10 Minutes
#define FAST_MODE_LENGTH 119999 //2 Minutes
int gameLength = GAME_LENGTH;

int toDefuse = NUM_MODULES; //base mode needs to defuse all modules
#define FAST_MODE_DEFUSE 1

bool gameWon = false;
bool gameLost = false;
volatile bool startGame = false;

const char *serialNum = "   04XB-HVC5-QVMM   ";

// HAL, clocks, timers, and a reset of the FPGAs
static void systemInit(void) {
    gameWon = false;
    gameLost = false;
    startGame = false;
    HAL_Init();
    __enable_irq();

    if (sysclk_config() != HAL_OK) _error_handler();
    if (initModuleLogic() != HAL_OK) _error_handler();
    if (TIM2_init() != HAL_OK
    || TIM1_init() != HAL_OK
    || timer_start() != HAL_OK) _error_handler();
    HAL_Delay(FPGA_CONFIGURE_WAIT_MS); // so the pulse comes after the FPGAs have loaded their designs
    initializeResetPin();
    resetSPIDevices();
}

// Reads the mode switch: normal or fast mode
static void modeInit(void) {
    initializeModePin();
    HAL_Delay(10);
    startState = HAL_GPIO_ReadPin(MODE_PIN_GPIO, MODE_PIN);
    gameLength = startState ? FAST_MODE_LENGTH : GAME_LENGTH;
    toDefuse = startState ? FAST_MODE_DEFUSE : NUM_MODULES;
}

// LCD, accelerometer, Input FPGA link and load cell; arms their interrupts last
static void hardwareInit(void) {
    // LCD: must come after sysclk_config(), its delay loop is timed from SystemCoreClock
    HD44780_init(&lcd);

    if (I2C1_init() != HAL_OK) _error_handler();

    initializeTilt(); // HAL_ERROR if the accelerometer didn't answer: tilt then stays off

    if (SPI1_init() != HAL_OK) _error_handler();
    if (SPI3_init() != HAL_OK) _error_handler();
    if (ADC1_init() != HAL_OK) _error_handler();

    //Last, arm the interrupts
    SPI1_arm();
    ADC1_arm();
}

// Waits for the first Input FPGA message, then until every input is in its starting position
static void verifySetup(void) {
    bool inputsMatch;
    resetSPIDevices();
    while(!SPI1_data_arrived); //wait until the first signal
    inputsMatch = true;
    for(int i = 0; i < NUM_INPUTS; ++i){
         if((curInputs[i] != startingInputs[i])) inputsMatch = false;
    }
    if(!inputsMatch){
        writeHD("\tReset Inputs\t", "\tReset Inputs\t");
        while(!inputsMatch){
            inputsMatch = true;
            for(int i = 0; i < NUM_INPUTS; ++i){
                if((curInputs[i] != startingInputs[i])) inputsMatch = false;
            }
        }
    }
}

// Waits for the player to flip the mode switch, then starts the clock and the game
static void beginGame(void) {
    startingAnimationLoad();
    startingAnimationPlay(13);
    writeHD("   Ready To Start?  ", "  Flip Mode Switch  ");
    while(startState == HAL_GPIO_ReadPin(MODE_PIN_GPIO, MODE_PIN));
    gameClockInit(gameLength);
    startGame = true;
    numMistakes = 0;
    HAL_Delay(MODE_SWITCH_DEBOUNCE);
    __HAL_GPIO_EXTI_CLEAR_IT(MODE_PIN);
    HAL_NVIC_ClearPendingIRQ(EXTI2_IRQn);
    startState = HAL_GPIO_ReadPin(MODE_PIN_GPIO, MODE_PIN);
    HAL_NVIC_EnableIRQ(EXTI2_IRQn);
}

// Output FPGA bench test: 1 builds the display test below as main() instead of the game.
// Set back to 0 to build the game.
#define OUTPUT_DISPLAY_TEST 0

#if OUTPUT_DISPLAY_TEST
#define TEST_FRAMES_PER_SECOND 15
#define TEST_HOLD_MS 500           // how long each LED pattern and state image stays up
#define TEST_MAX_MISTAKES 3

// Which step failed: read displayTestFailedStep in the debugger once it stops in _error_handler
enum {
    STEP_SPI3_INIT = 1, STEP_LEDS, STEP_START_LOAD, STEP_START_PLAY, STEP_STATES_LOAD,
    STEP_STATES_SELECT, STEP_WIN_LOAD, STEP_WIN_PLAY, STEP_LOSE_LOAD, STEP_LOSE_PLAY
};
static volatile int displayTestFailedStep = 0;

static void checkDisplayStep(int step, HAL_StatusTypeDef status) {
    if (status != HAL_OK) {
        displayTestFailedStep = step;
        _error_handler();
    }
}

// Runs every Output FPGA function in game order, then repeats:
// LEDs 0-3 -> starting animation -> all 32 states in file-name order -> win -> lose
int main(void) {
    systemInit();
    checkDisplayStep(STEP_SPI3_INIT, SPI3_init());

    while (true) {
        for (int mistakes = 0; mistakes <= TEST_MAX_MISTAKES; ++mistakes) {
            checkDisplayStep(STEP_LEDS, mistakeLEDs(mistakes));
            HAL_Delay(TEST_HOLD_MS);
        }
        checkDisplayStep(STEP_LEDS, mistakeLEDs(0));

        checkDisplayStep(STEP_START_LOAD, startingAnimationLoad());
        checkDisplayStep(STEP_START_PLAY, startingAnimationPlay(TEST_FRAMES_PER_SECOND));

        checkDisplayStep(STEP_STATES_LOAD, loadStates());
        // state number -> defused flags, module 0 as the leftmost digit (00000, 00001, ... 11111)
        for (int state = 0; state < (1 << NUM_MODULES); ++state) {
            int defused[NUM_MODULES];
            for (int module = 0; module < NUM_MODULES; ++module) {
                defused[module] = (state >> (NUM_MODULES - 1 - module)) & 1;
            }
            checkDisplayStep(STEP_STATES_SELECT, selectState(defused));
            HAL_Delay(TEST_HOLD_MS);
        }

        checkDisplayStep(STEP_WIN_LOAD, winningAnimationLoad(TEST_FRAMES_PER_SECOND)); // plays while loading
        checkDisplayStep(STEP_WIN_PLAY, winningAnimationPlay(TEST_FRAMES_PER_SECOND));
        checkDisplayStep(STEP_LOSE_LOAD, losingAnimationLoad(TEST_FRAMES_PER_SECOND));
        checkDisplayStep(STEP_LOSE_PLAY, losingAnimationPlay(TEST_FRAMES_PER_SECOND));
    }
}

#else
int main(void) {
    systemInit();
    modeInit();
    hardwareInit();
   // verifySetup();
    beginGame();

    // initializeTestPin(); // TEST ONLY
 //   writeHD("1test1",            // TEST ONLY
 //           "\t   2test2   \t"); // TEST ONLY

    // main loop
    loadStates();
    selectState(defusedModules);
    uint32_t lastTiltPollMs = HAL_GetTick();
    while (true){
        for(int i = 0; i < 5; i++){
            for(int j = 0; j < 4; ++j){
                HAL_Delay(10);
                mistakeLEDs(numMistakes);
                if(numDefused >= toDefuse){
                    gameWon = true;
                    break;
                }
                updateCheckTime(); // ends module 4's timed waits
                if(gameClockRemainingMs() <= 0 || numMistakes >= 3){
                    gameLost = true;
                    break;
                }
            }
            selectState(defusedModules);
            if (HAL_GetTick() - lastTiltPollMs >= TILT_POLL_INTERVAL_MS) {
                lastTiltPollMs = HAL_GetTick();
                updateTilt();
            }
            if(gameWon || gameLost) break;
        }
        if(gameWon || gameLost) break;
        writeHD(serialNum, timeAndWeight());
    }
    //game end loop
    ADC1_teardown();
    SPI1_teardown();
    if(gameWon){
        winningAnimationLoad(10);
        while(true){
            winningAnimationPlay(10);
        }
    } else {
        losingAnimationLoad(13);
        while(true){
            losingAnimationPlay(13);
        }
    }
}

#endif // OUTPUT_DISPLAY_TEST
