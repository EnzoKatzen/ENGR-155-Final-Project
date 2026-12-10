#include "main.h"

// HD44780 LCD wiring, 4-bit mode (Nucleo-32 header pin in the comment); D0-D3 are not connected
const HD44780 lcd = {
    .rs_gpio = GPIOA, .rs_pin = GPIO_PIN_1,    // A1
    .rw_gpio = GPIOA, .rw_pin = GPIO_PIN_3,    // A2
    .en_gpio = GPIOA, .en_pin = GPIO_PIN_8,    // D9
    .d4_gpio = GPIOA, .d4_pin = GPIO_PIN_11, // D10
    .d5_gpio = GPIOB, .d5_pin = GPIO_PIN_0,    // D3
    .d6_gpio = GPIOB, .d6_pin = GPIO_PIN_1,    // D6
    .d7_gpio = GPIOA, .d7_pin = GPIO_PIN_7,    // A6
    .interface_8_bit = false,
    .single_line = false,
    .font_5x10 = false
};

#define LCD_COLUMNS 20
#define LCD_TAB_WIDTH 4 // a '\t' in the text takes this many columns (same as the HD44780 library)

// Writes text at the start of row (0 or 1), padded with spaces to the full width so the
// previous text on that row is erased. Text longer than LCD_COLUMNS is cut off. A '\t' is
// written here as spaces rather than passed to the library, so it counts as LCD_TAB_WIDTH
// columns and a tab near the end is cut off at the edge too.
static void writeHDLine(uint8_t row, const char *text) {
    HD44780_cursor_to(&lcd, 0, row);
    size_t col = 0;
    for (const char *next = text; col < LCD_COLUMNS && *next != '\0'; ++next) {
        if (*next == '\t') {
            for (size_t space = 0; space < LCD_TAB_WIDTH && col < LCD_COLUMNS; ++space, ++col) {
                HD44780_put_char(&lcd, ' ');
            }
        } else {
            HD44780_put_char(&lcd, *next);
            ++col;
        }
    }
    for (; col < LCD_COLUMNS; ++col) {
        HD44780_put_char(&lcd, ' ');
    }
}

void writeHD(const char *line1, const char *line2) {
    writeHDLine(0, line1);
    writeHDLine(1, line2);
}

// TEST ONLY: remove this function and its call in main()
static void initializeTestPin(void) {
    GPIO_InitTypeDef gpio_config = {
        .Pin = MODE_PIN,
        .Mode = GPIO_MODE_OUTPUT_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_LOW
    };
    HAL_GPIO_WritePin(MODE_PIN_GPIO, MODE_PIN, GPIO_PIN_RESET);
    HAL_GPIO_Init(MODE_PIN_GPIO, &gpio_config);
}

#define testInputNum 3 // input number (curInputs index) whose changes toggle the test pin

// Toggles MODE_PIN whenever input testInputNum is the one that changed. Runs inside the
// SPI1 interrupt, so it must stay short.
void inputTestFunction(int inputChanged) {
    if (inputChanged == testInputNum) {
        HAL_GPIO_TogglePin(MODE_PIN_GPIO, MODE_PIN);
    }
}


// static void initializeModePin(void) {
//     GPIO_InitTypeDef gpio_config = {
//         .Pin = MODE_PIN,
//         .Mode = GPIO_MODE_INPUT,
//         .Pull = GPIO_NOPULL,
//     };
//     HAL_GPIO_Init(MODE_PIN_GPIO, &gpio_config);
// }

static void _error_handler(void) {
    // unrecoverable error, loop here indefinitely
    __disable_irq();
    while (true);
}

// char* timeAndWeight(void){
//     int msLeft = gameClockRemainingMs();
//     char fifthSeconds = ((msLeft % 1000) / 200) + '0';
//     int secondsLeft = msLeft / 1000;
//     char seconds = (secondsLeft % 10) + '0';
//     char tenSeconds = (secondsLeft % 60) / 10 + '0';
//     char minutes = (secondsLeft / 60) + '0';
    // static char text[15]
//     int weight = ADC_GetWeight();
//     for (size_t i = 4; i-- > 0; ) {
//         text[i] = (char)('0' + weight % 10);
//         weight /= 10;
//     }
//     text[4] = 'g';
//     text[5] = ' ';
//     text[6] = '\t';
//     text[7] = '\t';
//     text[8] = minutes;
//     text[9] = ':';
//     text[10] = tenSeconds;
//     text[11] = seconds;
//     text[12] = '.';
//     text[13] = fifthSeconds;
//     text[14] = '\0';
//     return text;
// }

// Tilt: holding the box tilted too far for too long counts as a mistake (tilt.c decides when;
// TILT_STRIKE_COOLDOWN there spaces the strikes out)
#define ACCEL_I2C_ADDRESS 0x4C        // MMA7660 7-bit address (fixed on the chip)
#define ACCEL_SAMPLE_RATE_120HZ 0b000 // AMSR: 120 samples/s, faster than the poll below
#define ACCEL_TILT_DEBOUNCE_OFF 0     // FILT: the tilt module does its own smoothing
#define TILT_POLL_INTERVAL_MS 20

static Accelerometer_HandleTypeDef accel = {
    .bus = &__I2C1_HANDLE,
    .address = ACCEL_I2C_ADDRESS,
    .config = {
        .active_mode = false,
        .sample_rate = ACCEL_SAMPLE_RATE_120HZ,
        .tilt_debounce = ACCEL_TILT_DEBOUNCE_OFF
    }
};
static TiltModule_HandleTypeDef tilt = {0};
static bool tiltEnabled = false; // false if the accelerometer didn't answer at startup

// The MMA7660 only takes configuration in standby, so: standby, configure, then go active.
static HAL_StatusTypeDef initializeTilt(void) {
    accel.config.active_mode = false;
    if (accel_write_mode(&accel) != HAL_OK || accel_write_config(&accel) != HAL_OK) {
        return HAL_ERROR;
    }
    accel.config.active_mode = true;
    if (accel_write_mode(&accel) != HAL_OK) {
        return HAL_ERROR;
    }
    tilt.last_tick = timer_read(); // so the first update doesn't count the time since power-on
    return HAL_OK;
}

// Reads the accelerometer and updates the tilt meter; a strike adds a mistake. A failed read,
// or one caught mid-update by the sensor (HAL_BUSY), is skipped and the next poll tries again.
static void updateTilt(void) {
    if (accel_read_data(&accel) != HAL_OK) {
        return;
    }
    tilt_module_update(&tilt, &accel);
    if (tilt.strike.pending) {
        tilt.strike.pending = false;
        addMistake();
    }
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

int main(void) {
    gameWon = false;
    gameLost= false;
    startGame = false;    
    // HAL and interrupt initialization
    HAL_Init();
    __enable_irq();

    // peripheral initialization
    if (sysclk_config() != HAL_OK) _error_handler();


    //Detect Current Mode
    // initializeModePin();
    // HAL_Delay(10);
    // int startState = HAL_GPIO_ReadPin(MODE_PIN_GPIO, MODE_PIN);
    // gameLength = startState ? FAST_MODE_LENGTH : GAME_LENGTH;
    // toDefuse = startState ? FAST_MODE_DEFUSE : NUM_MODULES;
    //initModuleLogic();
    // LCD: must come after sysclk_config(), its delay loop is timed from SystemCoreClock
//    HD44780_init(&lcd);

    if (
        TIM2_init() != HAL_OK
        || TIM1_init() != HAL_OK
        || timer_start() != HAL_OK) _error_handler();
    if (I2C1_init() != HAL_OK) _error_handler();

    //tiltEnabled = (initializeTilt() == HAL_OK);

    if (SPI1_init() != HAL_OK) _error_handler();
   // if (ADC1_init() != HAL_OK) _error_handler();

    //Last, arm the interrupts
    SPI1_arm();
   // ADC1_arm();
    
    // bool inputsMatch;
    // while(!SPI1_data_arrived); //wait until the first signal
    // inputsMatch = true;
    // for(int i = 0; i < NUM_INPUTS; ++i){
    //      if((curInputs[i] != startingInputs[i])) inputsMatch = false;
    // }
    // if(!inputsMatch){
    //     writeHD("\tReset Inputs\t", "\tReset Inputs\t");
    //     while(!inputsMatch){
//             inputsMatch = true;
    //         for(int i = 0; i < NUM_INPUTS; ++i){
    //             if((curInputs[i] != startingInputs[i])) inputsMatch = false;
    //         }
    //     }
    // }

    //startAnimation(); //TO IMPLEMENT
    
    
    // writeHD("   Ready To Start?  ", "  Flip Mode Switch  ");
    // while(startState == HAL_GPIO_ReadPin(MODE_PIN_GPIO, MODE_PIN));
    // gameClockInit(gameLength);
    // startGame = true;

    initializeTestPin(); // TEST ONLY
 //   writeHD("1test1",            // TEST ONLY
 //           "\t   2test2   \t"); // TEST ONLY

    // main loop
    uint32_t lastTiltPollMs = HAL_GetTick();
    while (true){
        // for(int i = 0; i < 5; i++){
        //     if (tiltEnabled && HAL_GetTick() - lastTiltPollMs >= TILT_POLL_INTERVAL_MS) {
        //         lastTiltPollMs = HAL_GetTick();
        //         updateTilt();
        //     }
        //     for(int j = 0; j < 4; ++j){
        //         HAL_Delay(10);
        //         if(defusedModules >= toDefuse){
        //             gameWon = true;
        //             break;
        //         }
        //         if(cardTimer >= 0){
        //             if(gameClockRemainingMs() <= cardTimer){
        //                 changeInput(20, 1);
        //                 cardTimer = -1;
        //             }
        //         }
        //         if(gameClockRemainingMs() <= 0 || numMistakes >= 3){
        //             gameLost = true;
        //             break;
        //         }
        //     }
        //     if(gameWon || gameLost) break;
        // }
        // if(gameWon || gameLost) break;
        // writeHD(serialNum, timeAndWeight());
    }
    //game end loop
    // while(true){
    //     ADC1_teardown();
    //     SPI1_teardown();
    //     if(gameWon) //winAnimation(); //To Implement
    //     else //loseAnimation; //To Implement
        
    // }
}

