// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Config > TrackerHead: asks the box on the USB cable how it is and tells it
// what to do, in SysEx messages (docs/tidal_box.md). The box never starts: it
// only answers, so nothing is sent unless this menu is open.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace tc {

// The messages are TrackerHead's (pi-box/README.md there): change both or neither.
// F0 7D 'T' 'H' type ... F7; 7D is the id for private use.
enum BoxMessage : uint8_t {
    kBoxAsk = 0x01,     // to the box: how are you?
    kBoxDo = 0x02,      // to the box: BoxCommand, value
    kBoxStatus = 0x41,  // from the box: flags, then texts that each end with 0
};
enum BoxCommand : uint8_t {
    kBoxWifi = 1,     // 0 off, 1 on
    kBoxPair = 2,     // 1: forget the keyboard and look for another
    kBoxPowerOff = 3,  // 1
    kBoxControllers = 4,  // MIDI controllers: 1 look for one more, 0 forget all
};
constexpr uint8_t kBoxFlagWifi = 1;  // Wi-Fi is switched on

struct BoxStatus {
    static constexpr int kText = 24;
    uint8_t flags = 0;
    char version[kText] = "", keyboard[kText] = "", network[kText] = "", controllers[kText] = "";
};

// receive() and send() run in the audio interrupt, the rest in the main loop.
class BoxLink {
   public:
    // A whole SysEx message, F0 to F7.
    void receive(const uint8_t* data, size_t size, uint32_t ms);
    // What to send now into out[kMaxSend]; 0 = nothing.
    static constexpr int kMaxSend = 8;
    int send(uint8_t* out, uint32_t ms);

    void open(bool on) { open_ = on; }  // the menu is on the screen: keep asking
    void command(BoxCommand what, uint8_t value);
    // True if something has changed since the last call, also when the box went
    // away (here() false, the texts empty).
    bool update(uint32_t ms);
    bool here() const { return here_; }
    const BoxStatus& status() const { return shown_; }

   private:
    BoxStatus in_;                   // the interrupt's
    volatile uint32_t count_ = 0;    // answers so far
    volatile uint32_t heard_ = 0;    // ms of the last
    volatile bool open_ = false;
    volatile bool pending_ = false;  // command_, value_
    volatile uint8_t command_ = 0, value_ = 0;
    uint32_t asked_ = 0;
    BoxStatus shown_;                // the main loop's
    uint32_t seen_ = 0;
    bool here_ = false;
};

}  // namespace tc
