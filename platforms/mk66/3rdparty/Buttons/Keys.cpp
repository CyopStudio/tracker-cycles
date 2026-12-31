#include "Keys.h"
#include "core_pins.h"
#include "cserial.h"
#include "i2cBusController.h"

const uint16_t Keys::holdTimeStepDiff[Keys::holdTimeStepsCount] = { 0, 100, 190, 235, 255, 270 };

void Keys::begin(uint8_t rows,
                 uint16_t cols,
                 uint8_t config,
                 I2cBusController* i2cBusController,
                 uint8_t* table,
                 void (*resetFunc)(void))
{
    resetTransmissionFunc = resetFunc;
    convertTable = table;
    this->rows = rows;
    this->cols = cols;
    this->config = config;

    this->i2cBusController = i2cBusController;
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
    if (!i2cBusController->startTransmission(0x34))
        return false;
    i2cBusController->sendByte(reg);
    i2cBusController->sendByte(data);
    if (i2cBusController->finishTransmission() == I2cBusController::OperationResult::kOK)
        return true;

    if (!ignoreError)
        refreshConfig();
    return false;
}

// false: *data is as it was
bool Keys::readByte(uint8_t reg, uint8_t* data, bool ignoreError)
{
    if (!i2cBusController->startTransmission(0x34))
        return false;
    i2cBusController->sendByte(reg);
    if (i2cBusController->finishTransmission() == I2cBusController::OperationResult::kOK &&
        i2cBusController->request(0x34, 0x01) == I2cBusController::OperationResult::kOK)
    {
        *data = i2cBusController->read();
        return true;
    }

    if (!ignoreError)
        refreshConfig();
    return false;
}

void Keys::enableInterrupt(uint8_t pin, void (*selfCheckFunction)(void))
{
    intPin = pin;
    pinMode(pin, INPUT_PULLUP);
    attachInterrupt(pin, selfCheckFunction, FALLING);
}

void Keys::disableInterrupt()
{
    detachInterrupt(intPin);
}

// Tracker Cycles: the chip's INT line only makes an edge when it goes low. If
// clearing it failed once, it stayed low, no edge came again and every button
// was dead, also after a restart (the power button doesn't cut the chip's
// power). So the level counts too, a failed read or clear is tried again, and
// once a second the chip is asked if it still has its settings.
uint8_t Keys::update()
{
    uint8_t result = 0;
    const uint32_t now = millis();
    const bool wanted = keyInt || !digitalRead(intPin);

    if ((keyInt && !failed) || now - lastCheckMs >= (wanted ? kRetryMs : kCheckMs))
    {
        result = 1;
        lastCheckMs = now;
        failed = !(wanted ? readEvents() : checkConfig());
        if (failed)
            keyInt = 1;
    }

    for (uint8_t i = 0; i < BUTTON_MAX; i++)
    {
        if (buttonPush[i] &&
            ((millis() - holdTimeMs[i]) > (holdTime - holdTimeStepDiff[holdFactor[i]])))
        {
            if (holdFactor[i] < holdTimeStepsCount - 1)
                holdFactor[i]++;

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
    if (resetTransmissionFunc != nullptr)
        resetTransmissionFunc();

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
