#include "Keys.h"
#include "TimeControl.h"
#include "fsl_gpio.h"
#include "i2cBusController.h"
#include "pin_mux.h"

const uint16_t Keys::holdTimeStepDiff[Keys::holdTimeStepsCount] = { 0, 100, 190, 235, 255, 270 };

void (*buttonsInterruptHandler)(void) = nullptr;
void (*gridInterruptHandler)(void) = nullptr;

extern "C"
{
    void GPIO2_Combined_16_31_IRQHandler()
    {
        uint32_t pins_flags = GPIO_GetPinsInterruptFlags(GPIO2);

        if (pins_flags && BOARD_INITPINS_BUTTONS_INTERRUPT_GPIO_PIN_MASK)
        {
            if (buttonsInterruptHandler != nullptr)
            {
                buttonsInterruptHandler();
            }
        }

        GPIO_ClearPinsInterruptFlags(GPIO2, pins_flags);
    }

    void GPIO2_Combined_0_15_IRQHandler()
    {
        uint32_t pins_flags = GPIO_GetPinsInterruptFlags(GPIO2);

        if (pins_flags && BOARD_INITPINS_PADS_INTERRUPT_GPIO_PIN_MASK)
        {
            if (gridInterruptHandler != nullptr)
            {
                gridInterruptHandler();
            }
        }

        GPIO_ClearPinsInterruptFlags(GPIO2, pins_flags);
    }
}

void Keys::begin(uint8_t rows, uint16_t cols, uint8_t config, uint8_t* table)
{
    i2cAddress = 0x34;
    convertTable = table;
    this->rows = rows;
    this->cols = cols;
    this->config = config;
    setupKeys(rows, cols, config, false);
}

void Keys::setupKeys(uint8_t rows, uint16_t cols, uint8_t config, bool ignoreErrors)
{
    writeByte(KP_GPIO1, rows, ignoreErrors);
    writeByte(KP_GPIO2, (0xff & cols), ignoreErrors);
    writeByte(KP_GPIO3, (0x03 & (cols >> 8)), ignoreErrors);

    currentConfig = config | AI;
    writeByte(CFG, currentConfig, ignoreErrors);
    writeByte(INT_STAT, 0x0F, ignoreErrors); // clear interrupt
}

uint8_t Keys::getRowMask(int rowIdx)
{
    return 1 << rowIdx;
}

uint16_t Keys::getColumnMask(int columnIdx)
{
    return 1 << columnIdx;
}

bool Keys::writeByte(uint8_t reg, uint8_t data, bool ignoreError)
{
    if (i2cBusController->sendData(i2cAddress, (uint32_t)reg, 1, &data, 1) ==
        I2cBusController::OperationResult::kOK)
        return true;

    if (!ignoreError)
        refreshConfig();
    return false;
}

// false: *data is as it was
bool Keys::readByte(uint8_t reg, uint8_t* data, bool ignoreError)
{
    uint8_t value = 0;
    if (i2cBusController->receiveData(i2cAddress, (uint32_t)reg, 1, &value, 1) ==
        I2cBusController::OperationResult::kOK)
    {
        *data = value;
        return true;
    }

    if (!ignoreError)
        refreshConfig();
    return false;
}

void Keys::enableInterrupt(void (*selfCheckFunction)(void), KeyType keyType)
{
    this->keyType = keyType;
    if (keyType == KeyType::kButtons)
    {
        buttonsInterruptHandler = selfCheckFunction;
    }
    else if (keyType == KeyType::kPads)
    {
        gridInterruptHandler = selfCheckFunction;
    }
}

void Keys::disableInterrupt(KeyType keyType)
{
    if (keyType == KeyType::kButtons)
    {
        buttonsInterruptHandler = nullptr;
    }
    else if (keyType == KeyType::kPads)
    {
        gridInterruptHandler = nullptr;
    }
}

bool Keys::lineLow()
{
    if (keyType == KeyType::kButtons)
        return !GPIO_PinRead(BOARD_INITPINS_BUTTONS_INTERRUPT_GPIO,
                             BOARD_INITPINS_BUTTONS_INTERRUPT_GPIO_PIN);
    return !GPIO_PinRead(BOARD_INITPINS_PADS_INTERRUPT_GPIO, BOARD_INITPINS_PADS_INTERRUPT_GPIO_PIN);
}

// Tracker Cycles: the chip's INT line only makes an edge when it goes low. If
// clearing it failed once, it stayed low, no edge came again and every button
// was dead. So the level counts too, a failed read or clear is tried again, and
// once a second the chip is asked if it still has its settings. (The same as
// platforms/mk66/3rdparty/Buttons.)
bool Keys::update()
{
    bool result = false;
    const uint32_t now = millis();
    const bool wanted = keyInt || lineLow();

    if ((keyInt && !failed) || now - lastCheckMs >= (wanted ? kRetryMs : kCheckMs))
    {
        result = true;
        lastCheckMs = now;
        failed = !(wanted ? readEvents() : checkConfig());
        if (failed)
            keyInt = 1;
    }

    for (uint8_t i = 0; i < BUTTON_MAX; i++)
    {
        if (buttonPush[i] &&
            ((millis() - holdTimeMs[i]) > (uint32_t)(holdTime - holdTimeStepDiff[holdFactor[i]])))
        {
            if (holdFactor[i] < holdTimeStepsCount - 1)
            {
                holdFactor[i]++;
            }

            holdTimeMs[i] = millis();
            onHold(i);
        }
    }

    return result;
}

bool Keys::readEvents()
{
    keyInt = 0; // before reading: an event from here on sets it again
    uint8_t count = 0;
    if (!readByte(KEY_LCK_EC, &count))
        return false;

    for (count &= 0x0F; count > 0; count--)
    {
        uint8_t key = 0;
        if (!readByte(KEY_EVENT_A, &key))
            return false;
        const uint8_t keyNumber = key & 0x7F;
        if (keyNumber == 0 || keyNumber > kKeysCount)
            continue;
        const uint8_t button = convertTable[keyNumber - 1];
        if (button >= BUTTON_MAX)
            continue;

        if (key & 0x80)
        {
            holdTimeMs[button] = millis();
            holdFactor[button] = 0;
            onPush(button);
            buttonPush[button] = 1;
        }
        else
        {
            onRelease(button);
            buttonPush[button] = 0;
        }
    }
    return writeByte(INT_STAT, 0x0F); // clear interrupt; events left make a new edge
}

bool Keys::checkConfig()
{
    uint8_t cfg = 0;
    if (!readByte(CFG, &cfg))
        return false;
    if (cfg != currentConfig)
        restoreConfig();
    return true;
}

void Keys::setOnPush(void (*funct)(uint8_t))
{
    onPush = funct;
}
void Keys::setOnRelease(void (*funct)(uint8_t))
{
    onRelease = funct;
}
void Keys::setOnHold(void (*funct)(uint8_t))
{
    onHold = funct;
}

uint8_t Keys::isButtonPressed(uint8_t n)
{
    return buttonPush[n];
}

void Keys::refreshConfig()
{
    i2cBusController->unblockBus();
    i2cBusController->init();

    uint8_t cfg = 0;
    if (readByte(CFG, &cfg, true) && cfg != currentConfig)
        restoreConfig();
}

// The chip lost its settings (and the releases of what was held)
void Keys::restoreConfig()
{
    for (int button = 0; button < BUTTON_MAX; button++)
    {
        if (buttonPush[button])
        {
            onRelease(button);
            buttonPush[button] = 0;
        }
    }

    setupKeys(rows, cols, config, true);
}
