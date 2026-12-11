#include "LUTs.h"
#include "main.h" // startGame

#define NUM_OUTPUTS 4   /* [next state, is mistake, module defused, card timer] */

enum { OUT_NEXT_STATE, OUT_MISTAKE, OUT_DEFUSED, OUT_TIMER};
// OUT_TIMER: > 0 starts a timed wait of that many ms of game-clock time (replacing any running one),
// 0 leaves the timer alone, TIMER_CANCEL stops it. When the wait runs out, updateCheckTime() sends
// the check-time input.
#define TIMER_CANCEL -1
#define NO_TIMER -1 // cardTimer value while no wait is running

// Every module's state tables live in one array of entries. A table (one state of one module) is a
// chain of entries: the table is the index of its first entry, and each entry links to the next.
#define MAX_MODULE_INPUTS 5    // most inputs any module has (module 1)
#define MAX_TABLE_ENTRIES 128  // room for all modules' entries together; initModuleLogic() checks it
#define EMPTY_TABLE -1         // a table with no entries; also ends a chain

typedef struct {
    int key[MAX_MODULE_INPUTS]; // input values, in the module's moduleXInputs order
    int keyLength;
    int outputs[NUM_OUTPUTS];   // [next state, is mistake, module defused, timer]
    int nextEntry;              // next entry of the same table, or EMPTY_TABLE
} TableEntry;

static TableEntry tableEntries[MAX_TABLE_ENTRIES];
static int usedTableEntries = 0;
static bool tablesOverflowed = false; // an addEntry() found no room; initModuleLogic() then fails

// Adds an entry to a table. The table is passed by address because its first entry changes.
static void addEntry(int *table, const int *key, int keyLength, const int *outputs) {
    if (usedTableEntries >= MAX_TABLE_ENTRIES || keyLength > MAX_MODULE_INPUTS) {
        tablesOverflowed = true;
        return;
    }
    TableEntry *entry = &tableEntries[usedTableEntries];
    memcpy(entry->key, key, keyLength * sizeof(int));
    entry->keyLength = keyLength;
    memcpy(entry->outputs, outputs, sizeof(entry->outputs));
    entry->nextEntry = *table;
    *table = usedTableEntries++;
}

// Returns the outputs of the table's entry for key, or NULL if the table has none
static const int *findEntry(int table, const int *key, int keyLength) {
    for (int index = table; index != EMPTY_TABLE; index = tableEntries[index].nextEntry) {
        const TableEntry *entry = &tableEntries[index];
        if (entry->keyLength == keyLength && memcmp(entry->key, key, keyLength * sizeof(int)) == 0) {
            return entry->outputs;
        }
    }
    return NULL;
}

volatile int numMistakes = 0;     //placeholder

void addMistake(void) {
    uint32_t primask = __get_PRIMASK(); //restore, not enable: the caller may already have interrupts off
    __disable_irq();
    ++numMistakes;
    __set_PRIMASK(primask);
}

void changeInput(int inputNum, int value) {
    uint32_t primask = __get_PRIMASK(); //restore, not enable: the caller may already have interrupts off
    __disable_irq();
    curInputs[inputNum] = value;
    checkInput(inputNum);
    __set_PRIMASK(primask);
}

volatile int cardTimer = NO_TIMER;

#define NUM_STATES_MODULE_0 7 // one per correct press so far (0-5), then defused (6)
#define NUM_STATES_MODULE_1 2 // initial, defused
#define NUM_STATES_MODULE_2 2 // initial, defused
#define NUM_STATES_MODULE_3 2 // initial, defused
#define NUM_STATES_MODULE_4 9 // see the MODULE_4_ states

//Each module's tables, one per state (index = state number)
int module0States[NUM_STATES_MODULE_0];
int module1States[NUM_STATES_MODULE_1];
int module2States[NUM_STATES_MODULE_2];
int module3States[NUM_STATES_MODULE_3];
int module4States[NUM_STATES_MODULE_4];
int *const moduleStates[NUM_MODULES] = {module0States, module1States, module2States, module3States, module4States};
const int numStatesPerModule[NUM_MODULES] = {NUM_STATES_MODULE_0, NUM_STATES_MODULE_1,
                                             NUM_STATES_MODULE_2, NUM_STATES_MODULE_3,
                                             NUM_STATES_MODULE_4};

volatile int currentState[NUM_MODULES]; //current state number of each module

volatile int numDefused = 0; //number of defused modules, starts at 0
volatile int defusedModules[NUM_MODULES] = {0}; //which modules are defused
volatile int curInputs[NUM_INPUTS]; //keeps track of the states of inputs, all start at 1 except for wires, Load Cell, Accelerometer, and Check Time
const int startingInputs[NUM_INPUTS] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};


// Card Reader, dialM, dialH, buttons[0-5], switches[0-4], wires[0-3], Load Cell, Accelerometer, Check Time

const int inputsPerModule[NUM_MODULES] = {4, 5, 4, 3, 3};

const int module0Inputs[] = {3, 4, 5, 6}; // buttons 0-3

// Module 0: press buttons 0, 1, 2, 3, 1, 1 in that order, one at a time. A wrong button (or two
// at once) is a mistake and starts the sequence over. Entries are indexes into module0Inputs.
#define MODULE_0 0
const int module0Sequence[] = {0, 1, 2, 3, 1, 1};
#define MODULE_0_SEQUENCE_LENGTH ((int) (sizeof(module0Sequence) / sizeof(module0Sequence[0])))
_Static_assert(NUM_STATES_MODULE_0 == MODULE_0_SEQUENCE_LENGTH + 1, "one state per step, plus defused");

// Module 1: turn switches 0-2 on and switch 3 off (raw values 0001, active low), then press button 4. Only button 4
// triggers the module; pressing it with any other switch pattern is a mistake.
#define MODULE_1 1
#define MODULE_1_SWITCHES 4
#define MODULE_1_BUTTON MODULE_1_SWITCHES // button 4's place in module1Inputs, after the switches
const int module1Inputs[] = {9, 10, 11, 12, 7}; // switches 0-3, then button 4
const int module1Pattern[MODULE_1_SWITCHES] = {INPUT_ACTIVE, INPUT_ACTIVE, INPUT_ACTIVE, INPUT_IDLE};
enum { MODULE_1_INITIAL, MODULE_1_DEFUSED };
_Static_assert(NUM_STATES_MODULE_1 == MODULE_1_DEFUSED + 1, "module 1 has two states");

// Module 2: cut wires 0 and 3, leave wires 1 and 2 connected. Every wire triggers the module.
// Cutting both right wires defuses it; cutting a wrong wire also ends it as defused, but is a mistake.
#define MODULE_2 2
#define MODULE_2_WIRES 4
#define WIRE_CONNECTED INPUT_ACTIVE // a connected wire grounds its input
#define WIRE_CUT INPUT_IDLE         // a cut wire is pulled up
const int module2Inputs[] = {14, 15, 16, 17}; // wires 0-3
const bool module2WiresToCut[MODULE_2_WIRES] = {true, false, false, true}; // wires 0 and 3
enum { MODULE_2_INITIAL, MODULE_2_DEFUSED };
_Static_assert(NUM_STATES_MODULE_2 == MODULE_2_DEFUSED + 1, "module 2 has two states");

// Module 3: turn dialM and dialH so both read low (0), then press button 5. Only button 5
// triggers the module; pressing it with either dial high is a mistake.
#define MODULE_3 3
#define MODULE_3_DIALS 2
#define MODULE_3_BUTTON MODULE_3_DIALS // button 5's place in module3Inputs, after the dials
const int module3Inputs[] = {1, 2, 8}; // dialM, dialH, then button 5
const int module3Pattern[MODULE_3_DIALS] = {INPUT_ACTIVE, INPUT_ACTIVE}; // both dials low (0)
enum { MODULE_3_INITIAL, MODULE_3_DEFUSED };
_Static_assert(NUM_STATES_MODULE_3 == MODULE_3_DEFUSED + 1, "module 3 has two states");

// Module 4: the load cell and card reader. With the card in (card reader low), press the load cell
// to normal weight, keep it there for 1 s and then 9 s more, with the card still in at each check:
// defused. Pressing without the card, or the card out at a check, is a mistake; the module then
// waits for the weight to be lifted and starts over. Overweight is a mistake; the module waits for
// normal weight and goes back to the step it was on, restarting that step's wait. Lifting the
// weight early starts over with no mistake. Only the load cell and check time trigger the module;
// the card reader is read when they do.
#define MODULE_4 4
const int module4Inputs[] = {18, 0, 20}; // load cell, card reader, check time
enum { MODULE_4_LOAD_CELL, MODULE_4_CARD, MODULE_4_CHECK_TIME, MODULE_4_INPUT_COUNT }; // places in module4Inputs
#define CARD_PRESENT INPUT_ACTIVE // the card reader reads low with a card in
#define CARD_ABSENT INPUT_IDLE
// The waits, in real time. The game clock times them, and it runs GAME_CLOCK_SLOW_FACTOR times
// slower while the load cell is pressed, so each is set to that much less game time.
#define MODULE_4_FIRST_WAIT_MS 1000
#define MODULE_4_SECOND_WAIT_MS 9000
#define MODULE_4_FIRST_WAIT_GAME_MS (MODULE_4_FIRST_WAIT_MS / GAME_CLOCK_SLOW_FACTOR)
#define MODULE_4_SECOND_WAIT_GAME_MS (MODULE_4_SECOND_WAIT_MS / GAME_CLOCK_SLOW_FACTOR)
enum {
    MODULE_4_BASE,
    MODULE_4_PRESSED_1,                // first wait running
    MODULE_4_PRESSED_2,                // second wait running
    MODULE_4_CARD_MISSING,             // the "middle" state: waits for the weight to be lifted
    MODULE_4_OVERWEIGHT_BASE,          // overweight states: wait for normal weight, then go back
    MODULE_4_OVERWEIGHT_1,
    MODULE_4_OVERWEIGHT_2,
    MODULE_4_OVERWEIGHT_CARD_MISSING,
    MODULE_4_DEFUSED
};
_Static_assert(NUM_STATES_MODULE_4 == MODULE_4_DEFUSED + 1, "one table per module 4 state");


const int *const moduleInputs[NUM_MODULES] ={module0Inputs, module1Inputs, module2Inputs, module3Inputs, module4Inputs};

#define NO_MODULE -1 //module numbers start at 0

// Key of a state's default entry: used when no other key of that state matches the inputs
static const int defaultKey[] = {-1};
#define DEFAULT_KEY_LENGTH 1
int triggerInputs[NUM_INPUTS] = {}; //which module each input belongs to, or NO_MODULE; set by initModuleLogic()


void initModule0(void);
void initModule1(void);
void initModule2(void);
void initModule3(void);
void initModule4(void);


// Checks what the init functions built: every state has a table and every next state exists
static HAL_StatusTypeDef checkTables(void) {
    if (tablesOverflowed) return HAL_ERROR;
    for (int module = 0; module < NUM_MODULES; ++module) {
        for (int state = 0; state < numStatesPerModule[module]; ++state) {
            int table = moduleStates[module][state];
            if (table == EMPTY_TABLE) return HAL_ERROR;
            for (int index = table; index != EMPTY_TABLE; index = tableEntries[index].nextEntry) {
                int nextState = tableEntries[index].outputs[OUT_NEXT_STATE];
                if (nextState < 0 || nextState >= numStatesPerModule[module]) return HAL_ERROR;
            }
        }
    }
    return HAL_OK;
}

HAL_StatusTypeDef initModuleLogic(void) {
    for (int i = 0; i < NUM_INPUTS; ++i) {
        triggerInputs[i] = NO_MODULE; //inputs no module claims below are ignored
    }
    usedTableEntries = 0;
    tablesOverflowed = false;
    for (int module = 0; module < NUM_MODULES; ++module) {
        currentState[module] = 0; //every module starts in its state 0
        for (int state = 0; state < numStatesPerModule[module]; ++state) {
            moduleStates[module][state] = EMPTY_TABLE;
        }
    }
    initModule0();
    initModule1();
    initModule2();
    initModule3();
    initModule4();
    return checkTables();
}

void checkInput(int inputNum) {

    if (!startGame || (inputNum < 0 || inputNum >= NUM_INPUTS)) return; //also skips NO_INPUT

    int curModule = triggerInputs[inputNum]; //then, find what module was used
    if(curModule != NO_MODULE){
        int numInputs = inputsPerModule[curModule]; //then, find how many inputs that module has

        //then, collect the values of that module's inputs, in the order its moduleXInputs list gives them
        int moduleValues[MAX_MODULE_INPUTS];
        for (int i = 0; i < numInputs; ++i) {
            int moduleInputNum = moduleInputs[curModule][i]; //input number
            moduleValues[i] = curInputs[moduleInputNum];
        }

        int table = moduleStates[curModule][currentState[curModule]]; //then, the table of the module's current state
        const int *results = findEntry(table, moduleValues, numInputs); //give that state the inputs and see the outputs
        if (results == NULL) { //if no defined state exists, use the default state
            results = findEntry(table, defaultKey, DEFAULT_KEY_LENGTH);
        }
        if (results == NULL) { //no default defined either: treat as a mistake
            addMistake();
            return;
        }

        currentState[curModule] = results[OUT_NEXT_STATE]; //checked in range by initModuleLogic()
        if (results[OUT_MISTAKE]) addMistake();
        if (results[OUT_DEFUSED] && !defusedModules[curModule]) {
            defusedModules[curModule] = 1;
            ++numDefused;
        }
        if (results[OUT_TIMER] > 0) {
            cardTimer = (int) gameClockRemainingMs() - results[OUT_TIMER];
        } else if (results[OUT_TIMER] == TIMER_CANCEL) {
            cardTimer = NO_TIMER;
        }
    }
}


void initModule0(void) {
    const int numInputs = inputsPerModule[MODULE_0];
    for (int i = 0; i < numInputs; i++) {
        triggerInputs[module0Inputs[i]] = MODULE_0;
    }

    const int defusedState = MODULE_0_SEQUENCE_LENGTH;
    int allReleased[NUM_INPUTS];
    for (int i = 0; i < numInputs; ++i) {
        allReleased[i] = INPUT_IDLE;
    }

    //State n = n buttons of the sequence pressed correctly so far
    //Module state outputs: [next state, is mistake, module defused, start card timer]
    for (int state = 0; state < defusedState; ++state) {
        int table = EMPTY_TABLE;
        int nextPressed[NUM_INPUTS]; //only the next button of the sequence down
        memcpy(nextPressed, allReleased, numInputs * sizeof(int)); //only the first numInputs are keys
        nextPressed[module0Sequence[state]] = INPUT_ACTIVE;
        int defusesModule = (state + 1 == defusedState);

        addEntry(&table, nextPressed, numInputs, (int[]){state + 1, 0, defusesModule, 0}); //right button: advance
        addEntry(&table, allReleased, numInputs, (int[]){state, 0, 0, 0});                 //release: stay, no mistake
        addEntry(&table, defaultKey, DEFAULT_KEY_LENGTH, (int[]){0, 1, 0, 0});              //anything else: mistake, start over
        module0States[state] = table;
    }

    int defusedTable = EMPTY_TABLE;
    addEntry(&defusedTable, defaultKey, DEFAULT_KEY_LENGTH, (int[]){defusedState, 0, 0, 0}); //defused: ignore everything
    module0States[defusedState] = defusedTable;

}

void initModule1(void) {
    const int numInputs = inputsPerModule[MODULE_1];
    triggerInputs[module1Inputs[MODULE_1_BUTTON]] = MODULE_1; //only button 4: flipping a switch alone does nothing

    //Module state outputs: [next state, is mistake, module defused, start card timer]
    int initialTable = EMPTY_TABLE;
    int key[NUM_INPUTS];

    //button 4 released, with any of the 16 switch patterns: nothing happens
    key[MODULE_1_BUTTON] = INPUT_IDLE;
    for (int pattern = 0; pattern < (1 << MODULE_1_SWITCHES); ++pattern) {
        for (int i = 0; i < MODULE_1_SWITCHES; ++i) {
            key[i] = (pattern >> i) & 1;
        }
        addEntry(&initialTable, key, numInputs, (int[]){MODULE_1_INITIAL, 0, 0, 0});
    }

    //button 4 pressed with switches 0-2 on and switch 3 off: defused
    memcpy(key, module1Pattern, sizeof(module1Pattern));
    key[MODULE_1_BUTTON] = INPUT_ACTIVE;
    addEntry(&initialTable, key, numInputs, (int[]){MODULE_1_DEFUSED, 0, 1, 0});

    //button 4 pressed with any other pattern: mistake, stay
    addEntry(&initialTable, defaultKey, DEFAULT_KEY_LENGTH, (int[]){MODULE_1_INITIAL, 1, 0, 0});

    int defusedTable = EMPTY_TABLE;
    addEntry(&defusedTable, defaultKey, DEFAULT_KEY_LENGTH, (int[]){MODULE_1_DEFUSED, 0, 0, 0}); //defused: ignore everything

    module1States[MODULE_1_INITIAL] = initialTable;
    module1States[MODULE_1_DEFUSED] = defusedTable;
}

void initModule2(void) {
    const int numInputs = inputsPerModule[MODULE_2];
    for (int i = 0; i < numInputs; i++) {
        triggerInputs[module2Inputs[i]] = MODULE_2;
    }

    //Module state outputs: [next state, is mistake, module defused, start card timer]
    //One entry per combination of cut wires (wire i is cut when bit i of cutPattern is set)
    int initialTable = EMPTY_TABLE;
    for (int cutPattern = 0; cutPattern < (1 << MODULE_2_WIRES); ++cutPattern) {
        int key[NUM_INPUTS];
        bool wrongWireCut = false;
        bool rightWiresAllCut = true;
        for (int wire = 0; wire < MODULE_2_WIRES; ++wire) {
            bool cut = (cutPattern >> wire) & 1;
            key[wire] = cut ? WIRE_CUT : WIRE_CONNECTED;
            if (cut && !module2WiresToCut[wire]) wrongWireCut = true;
            if (!cut && module2WiresToCut[wire]) rightWiresAllCut = false;
        }
        bool defuses = wrongWireCut || rightWiresAllCut;
        addEntry(&initialTable, key, numInputs,
                   (int[]){defuses ? MODULE_2_DEFUSED : MODULE_2_INITIAL, wrongWireCut, defuses, 0});
    }

    int defusedTable = EMPTY_TABLE;
    addEntry(&defusedTable, defaultKey, DEFAULT_KEY_LENGTH, (int[]){MODULE_2_DEFUSED, 0, 0, 0}); //defused: ignore everything

    module2States[MODULE_2_INITIAL] = initialTable;
    module2States[MODULE_2_DEFUSED] = defusedTable;
}

void initModule3(void) {
    const int numInputs = inputsPerModule[MODULE_3];
    triggerInputs[module3Inputs[MODULE_3_BUTTON]] = MODULE_3; //only button 5: turning a dial alone does nothing

    //Module state outputs: [next state, is mistake, module defused, start card timer]
    int initialTable = EMPTY_TABLE;
    int key[NUM_INPUTS];

    //button 5 released, with the dials in any of their 4 positions: nothing happens
    key[MODULE_3_BUTTON] = INPUT_IDLE;
    for (int pattern = 0; pattern < (1 << MODULE_3_DIALS); ++pattern) {
        for (int i = 0; i < MODULE_3_DIALS; ++i) {
            key[i] = (pattern >> i) & 1;
        }
        addEntry(&initialTable, key, numInputs, (int[]){MODULE_3_INITIAL, 0, 0, 0});
    }

    //button 5 pressed with both dials low: defused
    memcpy(key, module3Pattern, sizeof(module3Pattern));
    key[MODULE_3_BUTTON] = INPUT_ACTIVE;
    addEntry(&initialTable, key, numInputs, (int[]){MODULE_3_DEFUSED, 0, 1, 0});

    //button 5 pressed with either dial high: mistake, stay
    addEntry(&initialTable, defaultKey, DEFAULT_KEY_LENGTH, (int[]){MODULE_3_INITIAL, 1, 0, 0});

    int defusedTable = EMPTY_TABLE;
    addEntry(&defusedTable, defaultKey, DEFAULT_KEY_LENGTH, (int[]){MODULE_3_DEFUSED, 0, 0, 0}); //defused: ignore everything

    module3States[MODULE_3_INITIAL] = initialTable;
    module3States[MODULE_3_DEFUSED] = defusedTable;
}

// One module 4 table entry; the key is in module4Inputs order
static void addModule4Entry(int *table, int loadCell, int card, int checkTime, const int *outputs) {
    int key[MODULE_4_INPUT_COUNT];
    key[MODULE_4_LOAD_CELL] = loadCell;
    key[MODULE_4_CARD] = card;
    key[MODULE_4_CHECK_TIME] = checkTime;
    addEntry(table, key, MODULE_4_INPUT_COUNT, outputs);
}

// The same entry whether or not the card is in
static void addModule4EntryAnyCard(int *table, int loadCell, int checkTime, const int *outputs) {
    addModule4Entry(table, loadCell, CARD_PRESENT, checkTime, outputs);
    addModule4Entry(table, loadCell, CARD_ABSENT, checkTime, outputs);
}

void initModule4(void) {
    _Static_assert(MODULE_4_INPUT_COUNT == (int) (sizeof(module4Inputs) / sizeof(module4Inputs[0])), "module 4 input list");
    triggerInputs[module4Inputs[MODULE_4_LOAD_CELL]] = MODULE_4;
    triggerInputs[module4Inputs[MODULE_4_CHECK_TIME]] = MODULE_4; //the card reader alone does nothing

    //Module state outputs: [next state, is mistake, module defused, timer]
    //Any change a state doesn't list: stay, no mistake, timer left alone
    int tables[NUM_STATES_MODULE_4];
    for (int state = 0; state < NUM_STATES_MODULE_4; ++state) {
        tables[state] = EMPTY_TABLE;
        addEntry(&tables[state], defaultKey, DEFAULT_KEY_LENGTH, (int[]){state, 0, 0, 0});
    }

    //Base: pressing with the card in starts the first wait; without it, or overweight, is a mistake
    addModule4Entry(&tables[MODULE_4_BASE], LOAD_CELL_PRESSED, CARD_PRESENT, CHECK_TIME_IDLE,
                    (int[]){MODULE_4_PRESSED_1, 0, 0, MODULE_4_FIRST_WAIT_GAME_MS});
    addModule4Entry(&tables[MODULE_4_BASE], LOAD_CELL_PRESSED, CARD_ABSENT, CHECK_TIME_IDLE,
                    (int[]){MODULE_4_CARD_MISSING, 1, 0, TIMER_CANCEL});
    addModule4EntryAnyCard(&tables[MODULE_4_BASE], LOAD_CELL_OVERWEIGHT, CHECK_TIME_IDLE,
                           (int[]){MODULE_4_OVERWEIGHT_BASE, 1, 0, TIMER_CANCEL});

    //Pressed 1: when the first wait ends the card must still be in, then the second wait starts
    addModule4Entry(&tables[MODULE_4_PRESSED_1], LOAD_CELL_PRESSED, CARD_PRESENT, CHECK_TIME_DUE,
                    (int[]){MODULE_4_PRESSED_2, 0, 0, MODULE_4_SECOND_WAIT_GAME_MS});
    addModule4Entry(&tables[MODULE_4_PRESSED_1], LOAD_CELL_PRESSED, CARD_ABSENT, CHECK_TIME_DUE,
                    (int[]){MODULE_4_CARD_MISSING, 1, 0, TIMER_CANCEL});
    addModule4EntryAnyCard(&tables[MODULE_4_PRESSED_1], LOAD_CELL_EMPTY, CHECK_TIME_IDLE,
                           (int[]){MODULE_4_BASE, 0, 0, TIMER_CANCEL});
    addModule4EntryAnyCard(&tables[MODULE_4_PRESSED_1], LOAD_CELL_OVERWEIGHT, CHECK_TIME_IDLE,
                           (int[]){MODULE_4_OVERWEIGHT_1, 1, 0, TIMER_CANCEL});

    //Pressed 2: when the second wait ends with the card still in, defused
    addModule4Entry(&tables[MODULE_4_PRESSED_2], LOAD_CELL_PRESSED, CARD_PRESENT, CHECK_TIME_DUE,
                    (int[]){MODULE_4_DEFUSED, 0, 1, TIMER_CANCEL});
    addModule4Entry(&tables[MODULE_4_PRESSED_2], LOAD_CELL_PRESSED, CARD_ABSENT, CHECK_TIME_DUE,
                    (int[]){MODULE_4_CARD_MISSING, 1, 0, TIMER_CANCEL});
    addModule4EntryAnyCard(&tables[MODULE_4_PRESSED_2], LOAD_CELL_EMPTY, CHECK_TIME_IDLE,
                           (int[]){MODULE_4_BASE, 0, 0, TIMER_CANCEL});
    addModule4EntryAnyCard(&tables[MODULE_4_PRESSED_2], LOAD_CELL_OVERWEIGHT, CHECK_TIME_IDLE,
                           (int[]){MODULE_4_OVERWEIGHT_2, 1, 0, TIMER_CANCEL});

    //Card missing: wait for the weight to be lifted, then start over
    addModule4EntryAnyCard(&tables[MODULE_4_CARD_MISSING], LOAD_CELL_EMPTY, CHECK_TIME_IDLE,
                           (int[]){MODULE_4_BASE, 0, 0, 0});
    addModule4EntryAnyCard(&tables[MODULE_4_CARD_MISSING], LOAD_CELL_OVERWEIGHT, CHECK_TIME_IDLE,
                           (int[]){MODULE_4_OVERWEIGHT_CARD_MISSING, 1, 0, 0});

    //Overweight: back to normal weight returns to the step it was on (restarting its wait);
    //lifted straight off starts over
    addModule4EntryAnyCard(&tables[MODULE_4_OVERWEIGHT_BASE], LOAD_CELL_PRESSED, CHECK_TIME_IDLE,
                           (int[]){MODULE_4_BASE, 0, 0, 0});
    addModule4EntryAnyCard(&tables[MODULE_4_OVERWEIGHT_1], LOAD_CELL_PRESSED, CHECK_TIME_IDLE,
                           (int[]){MODULE_4_PRESSED_1, 0, 0, MODULE_4_FIRST_WAIT_GAME_MS});
    addModule4EntryAnyCard(&tables[MODULE_4_OVERWEIGHT_2], LOAD_CELL_PRESSED, CHECK_TIME_IDLE,
                           (int[]){MODULE_4_PRESSED_2, 0, 0, MODULE_4_SECOND_WAIT_GAME_MS});
    addModule4EntryAnyCard(&tables[MODULE_4_OVERWEIGHT_CARD_MISSING], LOAD_CELL_PRESSED, CHECK_TIME_IDLE,
                           (int[]){MODULE_4_CARD_MISSING, 0, 0, 0});
    for (int state = MODULE_4_OVERWEIGHT_BASE; state <= MODULE_4_OVERWEIGHT_CARD_MISSING; ++state) {
        addModule4EntryAnyCard(&tables[state], LOAD_CELL_EMPTY, CHECK_TIME_IDLE, (int[]){MODULE_4_BASE, 0, 0, 0});
    }

    //Defused: only the default entry, so everything is ignored
    for (int state = 0; state < NUM_STATES_MODULE_4; ++state) {
        module4States[state] = tables[state];
    }
}

void updateCheckTime(void) {
    uint32_t primask = __get_PRIMASK(); //restore, not enable: the caller may already have interrupts off
    __disable_irq();
    if (cardTimer >= 0 && gameClockRemainingMs() <= (uint32_t) cardTimer) {
        const int checkTimeInput = module4Inputs[MODULE_4_CHECK_TIME];
        cardTimer = NO_TIMER; //before checkInput(), which may start the next wait
        curInputs[checkTimeInput] = CHECK_TIME_DUE;
        checkInput(checkTimeInput);
        curInputs[checkTimeInput] = CHECK_TIME_IDLE; //a pulse: other inputs' checks always see it idle
    }
    __set_PRIMASK(primask);
}
