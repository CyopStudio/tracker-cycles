// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Encoders in code (docs/tidal_encoders.md): `ply E1(4)`, `# cutoff
// E2(1200)`. An encoder is a continuous pattern of numbers, like `sine`, whose
// value is where the knob stands; the (value) is written by the renderer and
// follows the knob. It has one position, 0..1; what that means
// comes from the function it is an argument of (its scale). Inside `range` or
// a sum it is the plain 0..1, and whole-number functions round what comes out.
//
// Main loop only (the engine reads the positions while it queries).
#pragma once
#include <stdint.h>

#include "engine.h"
#include "tree.h"

namespace tc {

class IdentitySet;

constexpr uint16_t kEncRound = 1 << 5;  // live App / Op nodes: round the values to whole numbers

extern EncoderState gEncoders[kEncoders];  // what the engine reads

// The encoder a node is (0..7), -1: none.
int encoderOf(const Program& p, uint16_t n);
int encoderLib(int i);  // its library id

// What an encoder means at one place in the code.
struct EncoderUse {
    uint16_t node = 0;      // the encoder's name in the tree
    uint32_t scale = 0;     // as stored in a live Fn node's b
    const char* owner = ""; // the function it sets ("" = none: plain 0..1)
    int steps = 20;         // clicks from one end to the other
    bool whole = false;     // values are whole: no steps between two clicks
};
EncoderUse encoderUse(const Program& p, uint16_t n);
// "E1(4)": the encoder node n as code. up / up2: its parent and that one's
// (0: looked up, slower), midi: in a MIDI block (ignored without up).
int encoderText(const Program& p, uint16_t n, uint16_t up, uint16_t up2, bool midi, char* buf, int cap);
int encoderNumber(float v, char* buf, int cap);  // a number as code: no zeros at the end

// The values typed in code just parsed, taken out of the tree at n (the tree
// has no values: they are in gEncoders). Returns how many encoders are in it
// (in order, the first `cap` in out), typed: with a value.
struct EncoderTyped {
    uint16_t node;
    bool typed;
    float value;
};
int encodersTyped(Program& p, uint16_t n, EncoderTyped* out, int cap);
// The first use of encoder i in the tree at `root`, lets included (node 0: none).
EncoderUse findEncoder(const Program& p, uint16_t root, int i, bool midi);
// The encoders the tree uses, a bit each.
uint32_t encodersIn(const Program& p, uint16_t root);

// evaluate: store each encoder's scale in the live copy (Fn b) and mark what
// whole-number functions round (kEncRound).
void encoderAnnotate(Program& live, uint16_t root, bool midi);

// The value at a use, now.
Val encoderValue(int i, uint32_t scale);
float encoderPos(int i, uint32_t scale);
// Encoder i now stands at `value` there, its new start value (it replaces a
// number, or the value was typed). A number outside the scale gets its own range.
void encoderLearn(int i, const EncoderUse& u, float value);

// Numbers in the place of encoders, as they stand now: those of `which` (bits)
// in the tree at n. live: an annotated tree (encoderAnnotate), else `range 1 8
// E1` in a whole-number function becomes its whole number.
void encodersToNumbers(Program& p, uint16_t n, uint32_t which, bool midi, bool live);
void encoderToNumber(Program& p, uint16_t n, float value);  // node n (in place; it keeps its id)

// `clicks` detents (signed) at a use; `fine`: the small steps (turned while
// pushed). `ms`: the time, for the bigger steps of fast turning. False: no change.
bool encoderTurn(int i, const EncoderUse& u, int clicks, bool fine, uint32_t ms);
// Push: back to the start value, or to the turned one again.
bool encoderPush(int i);

// MIDI devices' parameters have their own range (lo..hi of the identity file).
void encoderIdentities(const IdentitySet* ids);

// The line that keeps them in the lets' file: "-- encoders: 1=0.35 2=~0.8/0.5r1:0:5"
// (position, / its own start value, ~ = at the start value now, r = its own
// range: scale, from, to). "" if none was touched.
int encodersWrite(const EncoderState* e, char* buf, int cap);
bool encodersRead(EncoderState* e, const char* line, int len);  // false: not that line

}  // namespace tc
