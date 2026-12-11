#include "modules/LCDArray.h"
#include "modules/gameClock.h" // timeAndWeight
#include "periph/adc.h"        // timeAndWeight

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

#define MAX_SHOWN_WEIGHT 9999 // grams; the text has 4 digits for the weight

char* timeAndWeight(void){
    int msLeft = gameClockRemainingMs();
    char fifthSeconds = ((msLeft % 1000) / 200) + '0';
    int secondsLeft = msLeft / 1000;
    char seconds = (secondsLeft % 10) + '0';
    char tenSeconds = (secondsLeft % 60) / 10 + '0';
    char minutes = (secondsLeft / 60) + '0';
    static char text[15];
    int weight = ADC_GetWeight();
    if (weight < 0) weight = 0;                    // an empty load cell reads below 0 g
    if (weight > MAX_SHOWN_WEIGHT) weight = MAX_SHOWN_WEIGHT; // only 4 digits fit
    for (size_t i = 4; i-- > 0; ) {
        text[i] = (char)('0' + weight % 10);
        weight /= 10;
    }
    text[4] = 'g';
    text[5] = ' ';
    text[6] = '\t';
    text[7] = '\t';
    text[8] = minutes;
    text[9] = ':';
    text[10] = tenSeconds;
    text[11] = seconds;
    text[12] = '.';
    text[13] = fifthSeconds;
    text[14] = '\0';
    return text;
}
