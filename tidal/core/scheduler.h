// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Scheduler (plan step 4b, design docs/tidal_scheduler.md): queries each
// slot's pattern on the main loop a little ahead of time into per-slot
// single-producer / single-consumer rings; the audio interrupt (tick())
// only pops due entries and calls the voice interface.
//
// Portable, no heap. Two sides:
//   main loop: evaluate(), hush(), setCps(), update()   (the producer)
//   interrupt: tick()                                     (the consumer)
// Times on the main loop are samples (int64); entries carry a 32-bit block
// index (block = 128 samples) plus a sample offset inside the block.
#pragma once
#include <stdint.h>

#include "encoders.h"
#include "engine.h"
#include "qtime.h"
#include "tree.h"

namespace tc {

constexpr int kBlockSamples = 128;
constexpr int kRingSize = 128;           // entries per slot (power of two)
constexpr int kMaxMods = 10;
constexpr int kMaxPendingOffs = 8;       // per slot (MIDI chords)

// MIDI entry flags (in Entry::voices; docs/tidal_acid.md):
// Slide: hold this note until the next note-on on its channel has gone out
//   (a 303-style slide: the next note overlaps it), at most one block past
//   its end; a next note of the same pitch extends it instead (a tie).
// Tie: no note-on; the channel's held note lasts to this entry's end (and
//   takes its Slide flag). Nothing held: plays as a note.
constexpr uint8_t kEntrySlide = 1;
constexpr uint8_t kEntryTie = 2;

// Note: a note (sample or MIDI); Control: MIDI messages only (CC, bend,
// program, aftertouch: a MIDI event with no n / note), no note, no noteOff.
enum class EntryKind : uint8_t { Note = 0, Control = 1 };

// One trigger, 48 bytes. The control mapping (step 4c, mapping.h) fills
// everything but the timing; the interrupt applies it as given.
struct Entry {
    uint32_t block;      // absolute block index of the onset
    uint32_t dur;        // samples until the noteOff (0 = none, plays out)
    uint8_t offset;      // sample within the block (0..127)
    EntryKind kind;
    uint8_t chan;        // instrument (sample slots) / MIDI channel
    uint8_t note;
    uint8_t vel;         // sample: volume step 0..100, 255 = instrument's; MIDI: velocity
    uint8_t nmods;
    uint8_t modId[kMaxMods];
    uint16_t modVal[kMaxMods];
    uint8_t voices;      // sample: notes the slot lets ring, this one included (1-3; `voices`, default 1);
                         // MIDI: kEntrySlide / kEntryTie (docs/tidal_acid.md)
    uint8_t pad[1];      // pad[0]: the scheduler's own (lit steps: index while queueing)
};
static_assert(sizeof(Entry) == 48, "Entry must stay 48 bytes");

// Event -> entry (step 4c). Called on the main loop for every onset.
// `lenSamples` is the event's whole length in samples (for legato).
// Returns false to skip the event.
class Mapper {
public:
    virtual bool map(const Program& p, int slot, const Event& e, float samplesPerCycle, float lenSamples,
                     Entry& out) = 0;
    // Optional (host backends that keep more per entry than 32 bytes):
    // begin() before each query attempt's map() calls; commit() with the
    // sorted entries just before they are queued (may rewrite them).
    virtual void begin(int slot) { (void)slot; }
    virtual bool tracker() const { return false; }  // its entries are the Tracker's (TMod): sendControls works
    virtual void commit(int slot, Entry* e, int n) { (void)slot, (void)e, (void)n; }
};

// What the interrupt drives (playerEngine / MIDI on the device, a recorder
// in tests). Called from tick() only.
class Voice {
public:
    // `late` = blocks after the scheduled block (note-start cap, jitter).
    // Returns a tag the scheduler hands back to this note's noteOff (the
    // device: which of the slot's players, and that player's note number,
    // so a noteOff for a stolen voice is ignored).
    virtual uint16_t noteOn(int slot, const Entry& e, uint32_t late) = 0;
    // `chan` = the noteOn entry's chan (MIDI: the channel it went out on)
    virtual void noteOff(int slot, uint8_t chan, uint8_t note, uint8_t offset, uint16_t tag) = 0;
    virtual void allOff() = 0;
    // a due note of a muted slot: nothing plays, but its steps still light
    virtual void mutedNote(int slot, const Entry& e) { (void)slot, (void)e; }
};

// Single-producer / single-consumer ring of entries, in time order. The
// entries live in caller storage (SDRAM on the device); head / tail sit in
// the Scheduler object (internal RAM on the device: the interrupt reads
// them every block).
struct Ring {
    Entry* e;            // kRingSize entries
    volatile uint32_t head;  // written by the consumer
    volatile uint32_t tail;  // written by the producer
    uint32_t count() const { return tail - head; }
    uint32_t space() const { return kRingSize - count(); }
};

struct SchedulerStats {
    uint32_t dropped;     // entries too late when due (interrupt)
    uint32_t capped;      // note starts moved to a later block by the cap
    uint32_t skips;       // horizon skipped forward after a stall
    uint32_t queries;     // queries run
    uint32_t splits;      // windows halved (too many events / ring space)
    uint32_t superseded;  // mono slots: due starts skipped for a later due one
    uint32_t muted;       // due starts of muted slots (not played)
    uint32_t idleUpdates; // update() calls that returned at once (nothing due yet)
    uint32_t tied;        // MIDI: ties / same-pitch slides that extended a held note (no note-on)
    // per slot, when update() gets a clock: time in query windows (query,
    // mapping, sort; retries included), windows queued, longest window
    uint32_t slotUs[kSlots];
    uint32_t slotWindows[kSlots];
    uint32_t slotUsMax[kSlots];
};

// Lit steps (editor highlighting on the device, TC_EVENT_SRC): when an entry
// plays, the interrupt records the live program's source steps of its event.
constexpr int kLitSrc = 6;     // steps kept per entry (an acid line: time, note, oct, acc, slid)
constexpr int kLitFn = kMaxFnMarks;  // function marks kept per entry (every, sometimes ...)
constexpr int kLitRow = kLitSrc + kLitFn + 1;  // words per entry: steps, marks, the event's length
constexpr int kLitRing = 256;  // records between two takeLit() calls
struct LitRecord {
    uint32_t block;   // onset block
    uint32_t dur;     // samples (0 = plays out)
    uint8_t offset;   // sample in the block
    uint8_t slot;
    uint8_t n;        // src used
    uint8_t nfn;      // fn used
    uint16_t src[kLitSrc];  // live program node ids
    uint16_t fn[kLitFn];    // the same, | kFnOn (engine.h)
    uint16_t len;     // the event's length in blocks (also when the note plays out)
};
static_assert(sizeof(LitRecord) == 12 + 2 * kLitRow, "LitRecord: no padding");

// Interrupt hooks (device: disable / enable IRQs; host: none).
struct SchedulerHooks {
    void (*lock)();
    void (*unlock)();
};

// the `silence` in a punch's code (Scheduler::punch), 0 = none
uint16_t findSilence(Program& p, uint16_t root);

class Scheduler {
public:
    using Hooks = SchedulerHooks;
    // Entries of caller storage init() needs: the rings + a sort buffer.
    static constexpr int kStorageEntries = (kSlots + 1) * kRingSize;
    // No constructor work: placement-new it at run time (SDRAM is not
    // ready for static constructors on the device), then call init().
    // `live` is the scheduler's own program (evaluate copies blocks into
    // it); `buf` / `cap` the query output buffer; `storage` holds
    // kStorageEntries entries (main loop + interrupt, may be slow memory).
    // The object itself (~4 KB) holds what the interrupt reads every block.
    void init(Program* live, Event* buf, int cap, Mapper* mapper, Entry* storage,
              Hooks hooks = Hooks{nullptr, nullptr});

    // Sample rate as an exact fraction (MK66: 750000/17 = 44117.647 Hz).
    void setSampleRate(int64_t num, int64_t den);
    void setLookahead(uint32_t samples) {
        lookahead_ = samples;
        idleValid_ = false;
    }
    void setLateLimit(uint32_t blocks) { lateBlocks_ = blocks; }
    void setNoteStartCap(int n) { cap_ = n; }
    // Sample slots play at most n notes at a time (the device: n players
    // per track, docs/tidal_voices.md), and a start keeps at most its
    // Entry::voices - 1 others ringing (0 = n). Starts due in the same
    // block that a later one would cut at once are skipped (counted in
    // `superseded`, not by the cap): with voices 1 only the last plays.
    // n = 1: one note at a time, and a new note also cancels the slot's
    // pending noteOffs (as does n = 0, the default: no skipping). n >= 2:
    // noteOffs stay pending, each goes back with its noteOn's tag.
    void setSlotPlayers(int n) { players_ = n; }
    // Mute (Tidal's mute / solo, editor v2 Play + pad): a muted slot keeps
    // being queried and keeps its timing, but its notes don't play.
    void setMuted(int slot, bool on) {
        const uint16_t b = (uint16_t)(1u << slot);
        muted_ = (uint16_t)(on ? (muted_ | b) : (muted_ & ~b));
    }
    bool muted(int slot) const { return (muted_ >> slot) & 1; }
    void unmuteAll() { muted_ = 0; }
    void setMonoSlots(bool on) { players_ = on ? 1 : 0; }
    // Lit steps (optional; caller storage, may be slow memory): `src` holds
    // kLitSrcWords, `ring` kLitRing records. Without it nothing is kept.
    static constexpr int kLitSrcWords = (kSlots + 1) * kRingSize * kLitRow;
    void setLitStorage(uint16_t* src, LitRecord* ring) {
        litSrc_ = src;
        litRing_ = ring;
        litHead_ = litTail_ = 0;
    }
    // Main loop: the records since the last call, oldest first (if more than
    // kLitRing came, the oldest are gone). Returns how many were written.
    int takeLit(LitRecord* out, int cap);

    // ---- main loop ----------------------------------------------------------
    // Evaluate block `slot` of `edit` (a checked program): copies its tree
    // into the live program, switching at the time its launch mode gives.
    // False (and `err`) if the live program is full. `liveRoot` (optional)
    // gets the copy's root in the live program (0 for an empty block): the
    // copy has the same shape, so a backend can map its node ids (e.g. the
    // events' source steps) back to `edit`.
    bool evaluate(const Program& edit, int slot, Error& err, uint16_t* liveRoot = nullptr);
    void silence(int slot);           // `dN silence`, switching like evaluate
    void hush();                      // stop everything now
    // An encoder moved (encoders.h). The slots that use those of `encoders`
    // (bits), now or after the switch still to come:
    uint32_t encoderSlots(uint32_t encoders) const;
    void encoderFreeze(int i);  // what plays keeps its value as a number: the encoder goes elsewhere
    bool encoderPlays(int i, EncoderUse& u) const;  // the first of them, in the live program
    // What is queued from `lead` samples from now on is made again (the slot is
    // then to be refilled within `lead`, as with punch). Nothing before a
    // switch that isn't heard yet. False: nothing plays there.
    bool requery(int slot, uint32_t lead);
    // MIDI slots: the control messages the slot's pattern gives at this moment
    // and didn't with the encoders at `was`, sent by the next tick(), between
    // the notes (a pattern with gaps: those of its last note). Only CCs, pitch
    // bend and aftertouch. False: still busy with the last ones.
    bool sendControls(int slot, const EncoderState* was);
    // Everything that plays starts again at cycle `at`, now: what is queued is
    // thrown away, switches still to come have happened. The interrupt must
    // not call tick() meanwhile, and calls quiet() (docs/tidal_midi_clock.md).
    void restart(Q at);
    // The switch still to come of slot i doesn't happen (false: there is none
    // any more), or happens `lead` samples from now (the slot is then to be
    // refilled within `lead`, as with punch).
    bool cancelSwitch(int slot);
    bool switchNow(int slot, uint32_t lead);
    // the slot's own expression in the live program, inside a punch
    uint16_t plainRoot(int slot) const {
        const Slot& s = slot_[slot];
        return s.punched && s.punched == s.expr ? s.inner : s.expr;
    }
    // Punch-in: from `lead` samples from now on, slot `slot` plays `code`
    // (an expression of `tpl` with one `silence` in it, e.g. `ply 4 $
    // silence # crush 4`) with its own expression in the silence's place;
    // code 0: back to the plain expression. What was queued from then on is
    // thrown away, so update() has to refill the slot within `lead`. The
    // pattern keeps its place in the cycle, and qtrigger its trigger. A punch
    // over a punch replaces it. It never starts before cycle `notBefore`, nor
    // before a switch that is queued but not heard yet. False: nothing plays
    // there, a switch is pending, no punch to take off, no silence in
    // `code`, or the live program is full.
    // `from` / `to` (optional): the plain expression's root before and
    // after (the same shape; `from` stays valid until the next update()).
    bool punch(int slot, const Program& tpl, uint16_t code, uint32_t lead, uint16_t* from = nullptr,
               uint16_t* to = nullptr, Q notBefore = Q{0, 1});
    // the punch's own root in the live program (its expression with the plain one inside), 0 = none
    uint16_t punchRoot(int slot) const { return slot_[slot].punched; }
    bool punched(int slot) const { return slot_[slot].punched != 0; }
    // slots whose punch couldn't be queried (nested too deeply, too many
    // events) since the last call: they play their plain expression
    uint32_t takePunchFailed() {
        const uint32_t m = punchFailed_;
        punchFailed_ = 0;
        return m;
    }
    // The USB mirror (editor/usb_mirror.h, main loop): the entries of slot i queued
    // since the last call, one at a time, oldest first (nullptr: no more; valid
    // until the next update()). takeCut first: true if some it gave won't play
    // after all, those from sample `from` on. feedFrom(): forget the past.
    const Entry* takeQueued(int slot);
    const uint16_t* takenLit(int slot) const {  // its steps: kLitSrc live nodes, 0 = no more; nullptr: not kept
        return litSrc_ ? litSrc_ + (slot * kRingSize + ((fed_[slot] - 1) & (kRingSize - 1))) * kLitRow : nullptr;
    }
    bool takeCut(int slot, int64_t& from);
    void feedFrom();
    // The first entry not played yet of the sample slots that starts
    // instrument `chan`: its block, or false (background sample moves).
    bool nextStart(uint8_t chan, uint32_t& block) const;
    // What the slot plays now and, if a switch is pending, next: roots in the
    // live program (0 = nothing).
    void playingRoots(int slot, uint16_t& now, uint16_t& next) const {
        now = slot_[slot].expr;
        next = slot_[slot].pending ? slot_[slot].next : 0;
    }
    // Cycles per second (exact). Takes effect at the window boundary after
    // everything already queued (<= lookahead + one window from now).
    void setCps(Q cps);
    Q cps() const { return pendingCps_ ? nextCps_ : cur_.cps; }
    // Fill the rings. `clockUs` / `budgetUs` time-box the work (nullptr =
    // until every slot is queued `lookahead` ahead). Returns queries run.
    // Cheap to call every main-loop pass: after a call that ran out of work
    // it returns at once until the first block at which a slot needs a
    // query (or a cps change takes effect); evaluate / silence / hush /
    // setCps end that early.
    int update(uint32_t (*clockUs)() = nullptr, uint32_t budgetUs = 0);

    // Where notes of the slot started in the last bar that was queried, a bit
    // per 1/32 of a cycle. The slots of holdNotes() keep what they have.
    uint32_t notes(int slot) const { return notes_[slot]; }
    void holdNotes(uint32_t slots) { notesHeld_ = (uint16_t)slots; }

    // Slot state for the UI.
    bool playing(int slot) const { return slot_[slot].expr || slot_[slot].next; }
    const Error* error(int slot) const { return slot_[slot].failed ? &slot_[slot].err : nullptr; }
    Q horizon(int slot) const { return slot_[slot].h; }
    const SchedulerStats& stats() const { return stats_; }
    void resetStats();  // main loop; the interrupt's counters may lose a tick

    // Time conversion (main loop). Cycle -> absolute sample (floor).
    int64_t sampleAt(Q cycle) const;
    // Sample -> cycle, rounded down to 1/kNowGrid of a cycle.
    Q cycleAt(int64_t sample) const;
    static constexpr int kNowGrid = 4096;
    Q window() const;  // current query window W (cycles)
    Q cpsAt(Q cycle) const { return anchorFor(cycle).cps; }
    // Cycle the latest cps change takes effect at (0 if none yet).
    Q anchorCycle() const { return cur_.c0; }

    // ---- interrupt -----------------------------------------------------------
    // Called once per audio block: plays due entries, then advances the
    // block clock.
    void tick(Voice& v);
    void quiet(Voice& v);  // end the notes that sound
    uint32_t block() const { return block_; }

private:
    struct Anchor {
        Q c0;          // cycle
        int64_t s0;    // sample (integer part) at c0
        float s0f;     // fractional sample at c0, [0, 1)
        Q cps;
        int64_t num;   // samples per cycle = num / den
        int64_t den;
    };
    struct Slot {
        uint16_t expr;     // live program root playing now (0 = none)
        uint16_t next;     // pending root from `at` on (0 = silence)
        bool pending;      // a switch at `at` is pending
        Q at;              // switch cycle
        Q h;               // horizon: everything before h is queued
        Q trig;            // the cycle `expr` took effect at (qtrigger / trigger)
        bool keepTrig;     // the pending switch is a punch: `trig` stays
        uint16_t punched;  // the punch's root (= expr, or next while pending), 0 = none
        uint16_t inner;    // the plain expression inside it
        bool failed;
        Error err;
    };
    struct Off {
        uint32_t block;
        uint8_t offset;
        uint8_t note;
        uint8_t chan;
        bool active;
        bool slide;    // MIDI: kEntrySlide (sent after the next note-on)
        uint16_t tag;  // what the noteOn returned
    };

    Anchor makeAnchor(Q c0, int64_t s0, float s0f, Q cps) const;
    const Anchor& anchorFor(Q cycle) const;
    int64_t sampleAtAnchor(const Anchor& a, Q cycle, float* frac) const;
    Q nowCycle() const;
    void retireAnchor();
    void truncate(int slot, int64_t fromSample);
    void switchTo(int slot, uint16_t root, Q at);
    bool queryWindow(int slot, Q s, Q e);
    void takeNext(Slot& s);
    int eventsNow(int slot, Entry* out, int cap);
    void fail(int slot, const char* msg);
    void setIdle();
    uint16_t tieChannels(int i, uint32_t by) const;
    void releaseHeld(Voice& v, int i, uint32_t b, uint16_t onChans, uint16_t ties);
    void recordLit(int i, uint32_t h, const Entry& e);

    Program* live_;
    Event* buf_;
    int bufCap_;
    Mapper* mapper_;
    Hooks hooks_;
    int64_t fsNum_, fsDen_;
    uint32_t lookahead_;
    uint32_t lateBlocks_;
    int cap_;
    int players_;
    volatile uint16_t muted_;  // slot bits; written on the main loop, read by tick()
    bool idleValid_;       // update() may return at once before idleUntil_
    uint32_t idleUntil_;   // block

    Anchor cur_;           // valid from cur_.c0 on
    Anchor prev_;          // valid before cur_.c0 while hasPrev_
    bool hasPrev_;
    bool pendingCps_;      // a cps request waiting for prev_ to retire
    Q nextCps_;

    Slot slot_[kSlots];
    Entry* tmp_;           // kRingSize entries of the caller's storage
    SchedulerStats stats_;
    uint32_t punchFailed_ = 0;
    uint32_t notes_[kSlots];
    uint16_t notesHeld_;

    uint32_t fed_[kSlots];        // takeQueued: the next ring position
    int64_t cutFrom_[kSlots];
    uint16_t cut_;                // slots with a cutFrom_

    // interrupt side
    Ring ring_[kSlots];
    volatile uint32_t block_;
    volatile uint32_t hushReq_;   // incremented by hush()
    uint32_t hushSeen_;
    uint8_t rr_;                  // round-robin start among sample slots
    Off off_[kSlots][kMaxPendingOffs];
    uint8_t nOff_[kSlots];        // active entries per off_ row
    static constexpr uint32_t kNow = 4;  // sendControls
    struct NowEntry {
        Entry e;
        uint8_t slot;
    } now_[kNow];
    volatile uint32_t nowHead_, nowTail_;

    // lit steps (setLitStorage)
    uint16_t* litSrc_;            // per slot ring position, then the sort buffer's row
    LitRecord* litRing_;
    volatile uint32_t litHead_;   // written by the main loop
    volatile uint32_t litTail_;   // written by the interrupt
};

}  // namespace tc
