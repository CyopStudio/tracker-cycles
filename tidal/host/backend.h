// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Where evaluated code goes. Step 1: real Tidal in GHCi. Step 3 swaps in
// our own engine behind the same interface.
#pragma once
#include <stdint.h>

#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "encoders.h"
#include "engine.h"
#include "tree.h"

namespace tc {
class IdentitySet;
class Mirror;
}

namespace proto {

// Per-event highlighting (like Pulsar's): a sounding event names the
// mini-notation steps that made it, as their positions in the preorder
// list of steps of the statement it came from (atomOrder()). The editor
// renders the statements from its tree, so it maps them back to its own
// nodes by the statement's hash.
struct Highlight {
    int slot;
    uint32_t stmt;                // stmtHash() of the evaluated statement
    uint8_t n;
    uint16_t atom[tc::kMaxSrc];   // indices into atomOrder() of its expression
    uint8_t nfn;
    uint16_t fn[tc::kMaxFnMarks]; // functions it went through: the same indices, | kFnOn (engine.h)
    double on, off;               // steadySeconds() when it sounds / ends
};
uint32_t stmtHash(const std::string& stmt);  // FNV-1a of the trimmed text
double steadySeconds();
// Step nodes (the kinds the engine tags events with) of the tree at
// `root`, in preorder.
using tc::isStepAtom;
void atomOrder(const tc::Program& p, uint16_t root, std::vector<uint16_t>& out, bool asSplit = false);

class Backend {
public:
    virtual ~Backend() = default;
    virtual const char* name() const = 0;
    virtual bool alive() const = 0;
    // One Tidal statement, e.g. `d1 $ s "bd"`, `hush`, `setcps 0.5`.
    virtual void send(const std::string& stmt) = 0;
    // Pull any pending output into the log.
    virtual void poll() {}
    // Events that sounded since the last call (backends that know; the
    // engine backend). Appends to `out`.
    virtual void highlights(std::vector<Highlight>& out) { (void)out; }
    // Perform mode (EditorOutput::punch): the slots that took it; false: this
    // backend can't (BackendOutput then sends the whole statement).
    virtual bool punch(uint32_t slots, const std::string& code, int32_t from, uint32_t& done) {
        (void)slots, (void)code, (void)from, (void)done;
        return false;
    }
    virtual uint32_t punchFailed() { return 0; }
    virtual uint32_t notes(int slot, uint32_t hold) { return (void)slot, (void)hold, 0; }  // EditorOutput::notes
    // Launch (EditorOutput::requeue), as punch: false: this backend can't
    virtual bool requeue(uint32_t slots, bool now, uint32_t& done) {
        (void)slots, (void)now, (void)done;
        return false;
    }
    // Encoders (EditorOutput): false: this backend doesn't know them (real
    // Tidal): BackendOutput sends their values as numbers, and again when one moves
    virtual bool encodersTurned(uint32_t encoders) { return (void)encoders, false; }
    virtual void encoderFreeze(int i) { (void)i; }
    virtual bool encoderPlays(int i, tc::EncoderUse& u) { return (void)i, (void)u, false; }
    virtual bool clock(int32_t& cycle, float& part, float& cps) {
        (void)cycle, (void)part, (void)cps;
        return false;
    }
    // The mirror (editor/usb_mirror.h): the notes queued since the last call, with
    // the time they are heard, and the clock. start: forget the past. False:
    // this backend doesn't know its notes (real Tidal).
    virtual bool feed(tc::Mirror& m, bool start) { return (void)m, (void)start, false; }
    // of those notes: the editor's nodes for steps of a statement (Highlight), how many
    std::function<int(int slot, uint32_t stmt, const uint16_t* atom, int n, uint16_t* out)> editorSteps;
    virtual const char* mirrorName(int slot) { return (void)slot, ""; }  // inside exclusive(): a note's Entry::chan
    virtual void setIdentities(const tc::IdentitySet* ids) { (void)ids; }  // for the mirror's MIDI notes
    // Runs f while nothing else uses the engine (queryPattern's working set is
    // shared): the engine backend queries on its own thread.
    virtual void exclusive(const std::function<void()>& f) { f(); }
    // A project's instruments (lower case): `s` finds them in any case, as on
    // the Tracker. Set it inside exclusive().
    std::vector<std::string> instruments;
    std::deque<std::string> log;  // most recent last
    std::string failed;  // why the last send() didn't play (backends that know at once: the engine)
protected:
    void addLog(const std::string& line);
};

// Prints statements (headless runs, tests).
class PrintBackend : public Backend {
public:
    explicit PrintBackend(bool toStdout) : stdout_(toStdout) {}
    const char* name() const override { return "print"; }
    bool alive() const override { return true; }
    void send(const std::string& stmt) override;
private:
    bool stdout_;
};

// Runs `ghci -ghci-script <boot>` and writes statements to its stdin.
class GhciBackend : public Backend {
public:
    GhciBackend(const std::string& ghci, const std::string& boot);
    ~GhciBackend() override;
    const char* name() const override { return "ghci"; }
    bool alive() const override;
    void send(const std::string& stmt) override;
    void poll() override;
private:
    int pid_ = -1;
    int in_ = -1, out_ = -1;
    std::string partial_;
};

}  // namespace proto
