#include "modules/outputFPGA.h"
#include "modules/outputImages.h"
#include "periph/spi.h"
#include "LUTs.h" // NUM_MODULES

// MCU -> Output FPGA messages (see docs/ARCHITECTURE.md, "MCU -> Output FPGA protocol").
// The first byte starts with a 2-bit code:
#define CODE_SET_LEDS     0x00 // 00, then the 3 LED bits, then 3 ignored bits
#define CODE_STORE_IMAGE  0x40 // 01, then the 6-bit slot, then IMAGE_BYTES of image
#define CODE_SELECT_IMAGE 0x80 // 10, then the 6-bit slot
#define SLOT_MASK         0x3F
#define LED_COUNT         3
#define LED_SHIFT         3    // LED bits sit just below the code: 00 abc xxx

#define NUM_SLOTS 64
#define ANIMATION_FIRST_SLOT 32 // past the state images; see outputFPGA.h
#define MS_PER_SECOND 1000

_Static_assert(NUM_STATE_IMAGES == (1 << NUM_MODULES), "one state image per combination of modules");
_Static_assert(NUM_STATE_IMAGES <= ANIMATION_FIRST_SLOT, "states must fit below the animation slots");
_Static_assert(MAX_ANIMATION_FRAMES <= NUM_SLOTS, "an animation must fit in the FPGA");

// Which animation is in the animation slots, so a Play call can't show the wrong frames
static const ImageAnimation *loadedAnimation = NULL;

// One whole message: chip select stays low across both writes
static HAL_StatusTypeDef sendMessage(uint8_t firstByte, const uint8_t *rest, uint16_t restLength) {
    SPI3_beginMessage();
    HAL_StatusTypeDef status = SPI3_write(&firstByte, 1);
    if (status == HAL_OK && rest != NULL) {
        status = SPI3_write(rest, restLength);
    }
    SPI3_endMessage();
    return status;
}

static HAL_StatusTypeDef storeImage(uint8_t slot, const uint8_t *image) {
    return sendMessage(CODE_STORE_IMAGE | (slot & SLOT_MASK), image, IMAGE_BYTES);
}

static HAL_StatusTypeDef selectImage(uint8_t slot) {
    return sendMessage(CODE_SELECT_IMAGE | (slot & SLOT_MASK), NULL, 0);
}

static uint8_t animationSlot(uint8_t frame) {
    return (ANIMATION_FIRST_SLOT + frame) % NUM_SLOTS;
}

// Waits until framePeriodMs has passed since frameStartMs
static void waitForNextFrame(uint32_t frameStartMs, uint32_t framePeriodMs) {
    while (HAL_GetTick() - frameStartMs < framePeriodMs) {
    }
}

// Stores every frame of animation; with framesPerSecond > 0 each frame is also shown as soon
// as it is stored, so the animation plays while it uploads
static HAL_StatusTypeDef loadAnimation(const ImageAnimation *animation, uint32_t framesPerSecond) {
    uint32_t framePeriodMs = (framesPerSecond > 0) ? MS_PER_SECOND / framesPerSecond : 0;
    loadedAnimation = NULL; // partly overwritten until the loop finishes
    for (uint8_t frame = 0; frame < animation->frameCount; ++frame) {
        uint32_t frameStartMs = HAL_GetTick();
        HAL_StatusTypeDef status = storeImage(animationSlot(frame), animation->frames[frame]);
        if (status == HAL_OK && framesPerSecond > 0) {
            status = selectImage(animationSlot(frame));
            waitForNextFrame(frameStartMs, framePeriodMs);
        }
        if (status != HAL_OK) {
            return status;
        }
    }
    loadedAnimation = animation;
    return HAL_OK;
}

static HAL_StatusTypeDef playAnimation(const ImageAnimation *animation, uint32_t framesPerSecond) {
    if (loadedAnimation != animation || framesPerSecond == 0) {
        return HAL_ERROR;
    }
    uint32_t framePeriodMs = MS_PER_SECOND / framesPerSecond;
    for (uint8_t frame = 0; frame < animation->frameCount; ++frame) {
        uint32_t frameStartMs = HAL_GetTick();
        HAL_StatusTypeDef status = selectImage(animationSlot(frame));
        if (status != HAL_OK) {
            return status;
        }
        waitForNextFrame(frameStartMs, framePeriodMs);
    }
    return HAL_OK;
}

HAL_StatusTypeDef mistakeLEDs(int mistakes) {
    if (mistakes < 0) mistakes = 0;
    if (mistakes > LED_COUNT) mistakes = LED_COUNT;
    uint8_t ledBits = (uint8_t) ((1u << mistakes) - 1); // 0 -> 000, 1 -> 001, 2 -> 011, 3 -> 111
    return sendMessage(CODE_SET_LEDS | (uint8_t) (ledBits << LED_SHIFT), NULL, 0);
}

HAL_StatusTypeDef startingAnimationLoad(void) {
    return loadAnimation(&startingAnimation, 0);
}

HAL_StatusTypeDef startingAnimationPlay(uint32_t framesPerSecond) {
    return playAnimation(&startingAnimation, framesPerSecond);
}

HAL_StatusTypeDef loadStates(void) {
    // the starting animation may be partly overwritten from here on
    if (loadedAnimation == &startingAnimation) {
        loadedAnimation = NULL;
    }
    for (uint8_t state = 0; state < NUM_STATE_IMAGES; ++state) {
        HAL_StatusTypeDef status = storeImage(state, stateImages[state]);
        if (status != HAL_OK) {
            return status;
        }
    }
    return HAL_OK;
}

HAL_StatusTypeDef selectState(const volatile int *defused) {
    // defused[0] is the most significant bit, matching the image file names (images/modules)
    uint8_t state = 0;
    for (int module = 0; module < NUM_MODULES; ++module) {
        state = (uint8_t) ((state << 1) | (defused[module] ? 1u : 0u));
    }
    return selectImage(state);
}

HAL_StatusTypeDef winningAnimationLoad(uint32_t framesPerSecond) {
    return loadAnimation(&winningAnimation, framesPerSecond);
}

HAL_StatusTypeDef losingAnimationLoad(uint32_t framesPerSecond) {
    return loadAnimation(&losingAnimation, framesPerSecond);
}

HAL_StatusTypeDef winningAnimationPlay(uint32_t framesPerSecond) {
    return playAnimation(&winningAnimation, framesPerSecond);
}

HAL_StatusTypeDef losingAnimationPlay(uint32_t framesPerSecond) {
    return playAnimation(&losingAnimation, framesPerSecond);
}
