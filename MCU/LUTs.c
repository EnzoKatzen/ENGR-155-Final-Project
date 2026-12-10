#include "LUTs.h"
#include "main.h" // startGame

#define NUM_OUTPUTS 4   /* [next state, is mistake, module defused, card timer] */

enum { OUT_NEXT_STATE, OUT_MISTAKE, OUT_DEFUSED, OUT_TIMER};

struct intArr_dict {
    int *key;
    size_t key_len;
    int *intArr;
    UT_hash_handle hh;
};

//map is passed by address because HASH_ADD changes the head pointer
void add_intArr(struct intArr_dict **map, const int *key, size_t key_len, const int *intArr) {
    size_t key_bytes = key_len * sizeof(int);

    struct intArr_dict *entry = malloc(sizeof(*entry));
    if (entry == NULL) return;
    entry->key = malloc(key_bytes);
    entry->intArr = malloc(NUM_OUTPUTS * sizeof(int));
    if (entry->key == NULL || entry->intArr == NULL) {
        free(entry->key);
        free(entry->intArr);
        free(entry);
        return;
    }

    memcpy(entry->key, key, key_bytes);
    memcpy(entry->intArr, intArr, NUM_OUTPUTS * sizeof(int));
    entry->key_len = key_len;

    HASH_ADD_KEYPTR(hh, *map, entry->key, key_bytes, entry);
}

int *find_intArr(struct intArr_dict *map, const int *key, size_t key_len) {
    struct intArr_dict *entry = NULL;
    HASH_FIND(hh, map, key, key_len * sizeof(int), entry);
    return entry ? entry->intArr : NULL;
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

volatile int cardTimer = -1;
#define CARD_HOLD_TIMER 10000 //hold down card for 10 seconds

#define NUM_STATES_MODULE_0 5
#define NUM_STATES_MODULE_1 4
#define NUM_STATES_MODULE_2 4
#define NUM_STATES_MODULE_3 4
#define NUM_STATES_MODULE_4 4

//You could use an dict of intArr_dict instead of arrays, but at the scale we are using, there is really no advantage
struct intArr_dict *module0States[NUM_STATES_MODULE_0];
struct intArr_dict *module1States[NUM_STATES_MODULE_1];
struct intArr_dict *module2States[NUM_STATES_MODULE_2];
struct intArr_dict *module3States[NUM_STATES_MODULE_3];
struct intArr_dict *module4States[NUM_STATES_MODULE_4];
struct intArr_dict **moduleStates[NUM_MODULES] = {module0States, module1States, module2States, module3States, module4States};
const int numStatesPerModule[NUM_MODULES] = {NUM_STATES_MODULE_0, NUM_STATES_MODULE_1,
                                             NUM_STATES_MODULE_2, NUM_STATES_MODULE_3,
                                             NUM_STATES_MODULE_4};

struct intArr_dict *volatile modules[NUM_MODULES]; //current state of each module (the pointers change, the tables don't)

volatile int numDefused = 0; //number of defused modules, starts at 0
volatile int defusedModules[NUM_MODULES] = {0}; //which modules are defused
volatile int curInputs[NUM_INPUTS]; //keeps track of the states of inputs, all start at 0
//int startingInputs[NUM_INPUTS] = {}; //TO DO


const int inputsPerModule[NUM_MODULES] = {4, 0, 0, 0, 0};

const int module0Inputs[] = {3, 4, 5, 6};
const int module1Inputs[] = {NO_INPUT};
const int module2Inputs[] = {NO_INPUT};
const int module3Inputs[] = {NO_INPUT};
const int module4Inputs[] = {NO_INPUT};


const int *const moduleInputs[NUM_MODULES] ={module0Inputs, module1Inputs, module2Inputs, module3Inputs, module4Inputs};

#define NO_MODULE -1 //module numbers start at 0
int triggerInputs[NUM_INPUTS]; //which module each input belongs to, or NO_MODULE; set by initModuleLogic()


void initModule0(void);
// void initModule1(void);
// void initModule2(void);
// void initModule3(void);
// void initModule4(void);


void initModuleLogic(void) {
    for (int i = 0; i < NUM_INPUTS; ++i) {
        triggerInputs[i] = NO_MODULE;
    }
    initModule0();
    //initModule1();
    //initModule2();
    //initModule3();
    //initModule4();
}

void checkInput(int inputNum) {

    if (!startGame || (inputNum < 0 || inputNum >= NUM_INPUTS)) return; //also skips NO_INPUT

    int curModule = triggerInputs[inputNum]; //then, find what module was used
    if(curModule != NO_MODULE){
        size_t numInputs = inputsPerModule[curModule]; //then, find how many inputs that module has

        //then, collect the values of that module's inputs, in the order its moduleXInputs list gives them
        int moduleValues[NUM_INPUTS];
        for (size_t i = 0; i < numInputs; ++i) {
            int moduleInputNum = moduleInputs[curModule][i]; //input number
            moduleValues[i] = curInputs[moduleInputNum];
        }

        struct intArr_dict *curModuleState = modules[curModule]; //then, find the current state of the module
        int *results = find_intArr(curModuleState, moduleValues, numInputs); //give that state the inputs and see the outputs
        if (results == NULL) { //if no defined state exists, use the default state
            results = find_intArr(curModuleState, (int[]){-1}, 1);
        }
        if (results == NULL) { //no default defined either: treat as a mistake
            addMistake();
            return;
        }

        modules[curModule] = moduleStates[curModule][results[OUT_NEXT_STATE]];
        if (results[OUT_MISTAKE]) addMistake();
        if (results[OUT_DEFUSED] && !defusedModules[curModule]) {
            defusedModules[curModule] = 1;
            ++numDefused;
        }
        if (results[OUT_TIMER] == 1) cardTimer = ((int) gameClockRemainingMs()) - CARD_HOLD_TIMER;
        if (results[OUT_TIMER] == -1) cardTimer = -1;
    }
}


void initModule0(void) {
    for (int i = 0; i < inputsPerModule[0]; i++) {
        triggerInputs[module0Inputs[i]] = 0; //module 0
    }

    //An input that uses a module's input but does not match its states map is automatically a mistake
    //The default (base case) key is {-1} with a length of 1
    struct intArr_dict *module0State0 = NULL; //starting state
    struct intArr_dict *module0State1 = NULL; //state 1
    struct intArr_dict *module0State2 = NULL; //state 2
    struct intArr_dict *module0State3 = NULL; //state 3
    struct intArr_dict *module0State4 = NULL; //defused state
        
    //Module state outputs: [next state, is mistake, module defused, start card timer]
    add_intArr(&module0State0, (int[]){1, 0, 0, 0}, inputsPerModule[0], (int[]){1, 0, 0, 0}); //press button 0 to advance
    add_intArr(&module0State1, (int[]){0, 1, 0, 0}, inputsPerModule[0], (int[]){2, 0, 0, 0}); //press button 1 to advance
    add_intArr(&module0State2, (int[]){0, 0, 1, 0}, inputsPerModule[0], (int[]){3, 0, 0, 0}); //press button 2 to advance
    add_intArr(&module0State3, (int[]){0, 0, 0, 1}, inputsPerModule[0], (int[]){4, 0, 1, 0}); //press button 3 to defuse this module
    add_intArr(&module0State4, (int[]){0, 0, 0, 0}, inputsPerModule[0], (int[]){4, 0, 0, 0}); //is defused

    add_intArr(&module0State0, (int[]){0, 0, 0, 0}, inputsPerModule[0], (int[]){0, 0, 0, 0}); //release: stay, no mistake
    add_intArr(&module0State1, (int[]){0, 0, 0, 0}, inputsPerModule[0], (int[]){1, 0, 0, 0}); //release: stay, no mistake
    add_intArr(&module0State2, (int[]){0, 0, 0, 0}, inputsPerModule[0], (int[]){2, 0, 0, 0}); //release: stay, no mistake
    add_intArr(&module0State3, (int[]){0, 0, 0, 0}, inputsPerModule[0], (int[]){3, 0, 0, 0}); //release: stay, no mistake

    add_intArr(&module0State0, (int[]){-1},         1,                  (int[]){0, 1, 0, 0}); //base case at this state: is a mistake
    add_intArr(&module0State1, (int[]){-1},         1,                  (int[]){0, 1, 0, 0}); //base case at this state: is a mistake, and resets
    add_intArr(&module0State2, (int[]){-1},         1,                  (int[]){0, 1, 0, 0}); //base case at this state: is a mistake, and resets
    add_intArr(&module0State3, (int[]){-1},         1,                  (int[]){0, 1, 0, 0}); //base case at this state: is a mistake, and resets
    add_intArr(&module0State4, (int[]){-1},         1,                  (int[]){4, 0, 0, 0}); //base case at this state: is defused



    module0States[0] = module0State0;
    module0States[1] = module0State1;
    module0States[2] = module0State2;
    module0States[3] = module0State3;
    module0States[4] = module0State4;

    modules[0] = module0State0; //start in state 0
}