// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The button driver on a made-up TCA8418: whatever fails on the bus, the
// buttons come back by themselves. Built twice: the Original's
// (platforms/mk66/3rdparty/Buttons) here, the Mini's and Tracker+'s
// (platforms/imx/source/Drivers) by test_keys_imx.cpp.
#include <stdio.h>
#include <string.h>

#ifndef KEYS_IMX
#define KEYS_NS keys_mk66
#define KEYS_TEST testKeys
#define KEYS_NAME "Original"
namespace KEYS_NS {
#include "../../platforms/mk66/3rdparty/Buttons/Keys.cpp"
#else
#define KEYS_NS keys_imx
#define KEYS_TEST testKeysImx
#define KEYS_NAME "Mini, Tracker+"
namespace KEYS_NS {
#include "../../platforms/imx/source/Drivers/Keys.cpp"
#endif

namespace {

uint32_t gMs = 0;
void (*gIsr)() = nullptr;

struct Chip : I2cBusController {
    uint8_t reg[256] = {}, fifo[10] = {}, tx[4] = {}, rx = 0, at = 0;
    int n = 0, ntx = 0, failIn = -1, failFor = 0;  // transfer failIn from now, and failFor in all
    bool low = false;
    void line() {  // INT: low while something is pending
        const bool l = (reg[INT_STAT] & 1) && (reg[CFG] & Keys::KE_IEN);
        if (l && !low && gIsr) gIsr();
        low = l;
    }
    void event(int key, bool down) {
        if (!(reg[CFG] & Keys::KE_IEN) || !reg[KP_GPIO1]) return;  // not set up
        if (n < 10) fifo[n++] = (uint8_t)(key | (down ? 0x80 : 0));
        reg[INT_STAT] |= 1;
        line();
    }
    void lose() { memset(reg, 0, sizeof reg), n = 0, line(); }  // a brown-out
    bool fails() {
        if (failIn > 0) return failIn--, false;
        if (failIn < 0 || !failFor) return false;
        return failFor--, true;
    }
    void init() override {}
    void setTimeout(uint32_t) override {}
    bool isBusIdle() override { return true; }
    void write(uint8_t r, uint8_t v) {
        reg[r] = r == INT_STAT ? (uint8_t)(reg[r] & ~v) : v;
        line();
        if (r == INT_STAT && n) reg[r] |= 1, line();  // 50 us later (INT_CFG)
    }
    uint8_t take(uint8_t r) {
        if (r != KEY_EVENT_A) return r == KEY_LCK_EC ? (uint8_t)n : reg[r];
        const uint8_t e = n ? fifo[0] : 0;
        if (n) memmove(fifo, fifo + 1, (size_t)--n);
        return e;
    }
#ifndef KEYS_IMX
    bool startTransmission(uint8_t) override { return ntx = 0, true; }
    void sendByte(uint8_t d) override { tx[ntx++] = d; }
    OperationResult finishTransmission(bool, int*) override {
        if (fails()) return kError;
        at = tx[0];
        if (ntx > 1) write(at, tx[1]);
        return kOK;
    }
    OperationResult sendTransmission(bool) override { return kOK; }
    OperationResult request(uint8_t, size_t) override {
        if (fails()) return kError;
        rx = take(at);
        return kOK;
    }
    uint8_t read() override { return rx; }
    bool isDataToReceive() override { return false; }
#else
    OperationResult sendData(uint8_t, uint32_t r, uint32_t, void* d, uint32_t) override {
        if (fails()) return kError;
        write((uint8_t)r, *(uint8_t*)d);
        return kOK;
    }
    OperationResult receiveData(uint8_t, uint32_t r, uint32_t, void* d, uint32_t) override {
        if (fails()) return kError;
        *(uint8_t*)d = take((uint8_t)r);
        return kOK;
    }
#endif
    void unblockBus() override {}
};

Chip* gChip;
Keys* gKeys;
int gPresses, gReleases;
uint8_t gTable[80];

void run(int ms) {
    for (; ms > 0; ms--) gMs++, gKeys->update();
}
bool works() {  // a press and a release arrive
    run(5);
    const int p = gPresses, r = gReleases;
    gChip->event(7, true), run(30);
    gChip->event(7, false), run(30);
    return gPresses == p + 1 && gReleases == r + 1 && !gKeys->isButtonPressed(6);
}

}  // namespace

uint32_t millis() { return gMs; }
#ifndef KEYS_IMX
uint8_t digitalRead(uint8_t) { return !gChip->low; }
void pinMode(uint8_t, uint8_t) {}
void attachInterrupt(uint8_t, void (*f)(void), int) { gIsr = f; }
void detachInterrupt(uint8_t) { gIsr = nullptr; }
#else
uint32_t GPIO_PinRead(int port, uint32_t pin) { return port != 2 || pin != 25 || !gChip->low; }
uint32_t GPIO_GetPinsInterruptFlags(int) { return 0; }
void GPIO_ClearPinsInterruptFlags(int, uint32_t) {}
#endif

}  // namespace KEYS_NS

using namespace KEYS_NS;

void KEYS_TEST(int& pass, int& fail) {
    auto check = [&](bool ok, const char* what, int k = 0) {
        if (ok) pass++;
        else fail++, printf("FAIL keys: %s (%d)\n", what, k);
    };
    for (int i = 0; i < 80; i++) gTable[i] = i < 48 ? (uint8_t)i : 255;
    const uint8_t cfg = Keys::KE_IEN | Keys::OVR_FLOW_IEN | Keys::INT_CFG | Keys::OVR_FLOW_M;
    Chip chip;
    gChip = &chip;
    auto start = [&](Keys& k) {
        gKeys = &k, gIsr = nullptr;
        k.setOnPush([](uint8_t) { gPresses++; });
        k.setOnRelease([](uint8_t) { gReleases++; });
        k.setOnHold([](uint8_t) {});
#ifndef KEYS_IMX
        k.begin(255, 511, cfg, &chip, gTable, nullptr);
        k.enableInterrupt(0, [] { gKeys->keyInt = 1; });
#else
        k.setController(&chip);
        k.begin(127, 255, cfg, gTable);
        k.enableInterrupt([] { gKeys->keyInt = 1; }, Keys::KeyType::kButtons);
        gIsr = buttonsInterruptHandler;
#endif
    };
    Keys a;
    start(a);
    check(works(), "press and release");
    // every transfer of a press and a release fails once, or a few in a row
    for (int in = 0; in < 14; in++)
        for (int len = 1; len < 6; len++) {
            chip.failIn = in, chip.failFor = len;
            chip.event(3, true), run(3), chip.event(3, false), run(200);
            chip.failIn = -1;
            check(works(), "after a failed transfer", in * 10 + len);
        }
    run(1200);
    chip.lose();
    run(1200);
    check(works(), "the chip lost its settings");
    chip.event(70, true), run(30);  // no such button
    check(works(), "an unknown key");
    // restarted with the chip still powered and its line low
    gIsr = nullptr;
    chip.event(5, true), chip.event(5, false);
    Keys b;
    start(b);
    gKeys->keyInt = 0;  // its edge was missed
    run(30);
    check(works(), "after a restart");
    printf("keys (%s): ok\n", KEYS_NAME);
}
