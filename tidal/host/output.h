// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The prototype's EditorOutput (tidal/editor/editor.h): turns the editor's
// results into Tidal statements for a Backend (GHCi, our engine, or print),
// as the prototype always did, writes the file on Save, and maps the engine
// backend's highlights (statement + step index) back to the editor's nodes.
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "backend.h"
#include "editor.h"

namespace proto {

class BackendOutput : public tc::EditorOutput {
public:
    explicit BackendOutput(Backend* b) : backend_(b) {}
    // Backend::editorSteps
    int editorSteps(int slot, uint32_t stmt, const uint16_t* atom, int n, uint16_t* out) const;
    tc::Mirror* mirror = nullptr;  // told of what is evaluated and of moves
    std::string path;  // where Save writes ("" = nowhere yet)

    bool evaluate(const tc::Program& p, int slot, tc::Label& msg) override;
    void silence(int slot) override;
    void hush() override;
    void mute(int slot, bool on) override;
    void unmuteAll() override;
    void setCps(const tc::Program& p) override;
    bool save(const tc::Program& p, tc::Label& msg) override;
    int litSteps(Lit* out, int cap) override;
    uint32_t punch(uint32_t slots, const char* code, int32_t from) override;
    uint32_t punchFailed() override { return backend_ ? backend_->punchFailed() : 0; }
    uint32_t notes(int slot, uint32_t hold) override { return backend_ ? backend_->notes(slot, hold) : 0; }
    uint32_t requeue(uint32_t slots, Requeue how) override;
    void encodersTurned(uint32_t encoders) override;
    int encoderPace() override { return encodersKnown() ? 50 : 200; }
    void encoderFreeze(int i) override;
    bool encoderPlays(int i, tc::EncoderUse& u) override;
    tc::Program* spareProgram() override {
        static tc::Program p;
        return &p;
    }
    bool clock(int32_t& cycle, float& part, float& cps) override { return backend_ && backend_->clock(cycle, part, cps); }
    // pages: the project's files kept in memory (page 0 starts as the loaded
    // file; Save writes the page shown, with the lets, to `path`)
    bool pageFiles() const override { return true; }
    bool readFile(int id, const char*& text, int& len, tc::Label& msg) override;
    bool writeFile(int id, const tc::Program* p, const char* text, int len, tc::Label& msg) override;
    void relink(const tc::Program& p, int slot) override;
    char* scratch(int& cap) override {
        static char buf[65536];
        cap = (int)sizeof buf;
        return buf;
    }

    // The statement for slot's selected block ("d1 $ ..."; MIDI slots are
    // routed to SuperDirt's MIDI target); "" + err if it doesn't fit.
    static std::string evalText(const tc::Program& p, int slot, std::string* err = nullptr);

private:
    bool evaluateNow(const tc::Program& p, int slot, tc::Label& msg);
    Backend* backend_;
    struct Evaluated {
        uint32_t stmt;                // stmtHash of what was sent
        std::vector<uint16_t> atoms;  // its steps, atomOrder() of the block's expression
    };
    std::vector<Evaluated> evaluated_[tc::kSlots];  // newest last, a few kept
    std::string before_[tc::kSlots];  // the one before a queued one (Launch), "" = none queued
    std::string sent_[tc::kSlots];  // each slot's last statement
    // the code of each slot whose encoders are sent as numbers
    std::unique_ptr<tc::Program> turning_[tc::kSlots];
    bool encodersKnown() const { return backend_ && backend_->encodersTurned(0); }
    static std::string numbered(const tc::Program& p, int slot, std::string* err);
    std::vector<Lit> pending_;
    std::map<int, std::string> files_;
    void send(const std::string& s) {
        if (backend_) backend_->send(s);
    }
};

// The backend the prototype runs with (view / window / headless keys use it).
Backend* appBackend();
void setAppBackend(Backend* b);

// Load / save files for the editor (the model itself does no file I/O).
bool loadFile(tc::Editor& ed, const std::string& path, std::string& err);
// Headless `lit`: each playing block with the steps lit since the last call
// marked [[step]] (clears the editor's list).
std::string litReport(tc::Editor& ed);

}  // namespace proto
