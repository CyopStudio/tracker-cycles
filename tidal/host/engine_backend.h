// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Plan step 3: our own engine + scheduler behind the prototype's Backend
// interface, sending SuperDirt OSC (/dirt/play bundles) like Tidal does.
// Runs the scheduler the way the device will: a "main loop" thread calls
// update(), an "audio" thread calls tick() every 128 samples of real time;
// tick() sends each due entry as an OSC bundle timestamped at its exact
// sample time + latency (Tidal's oLatency).
#pragma once
#include <memory>
#include <string>

#include "backend.h"

namespace proto {

class EngineBackend : public Backend {
public:
    // host / port of SuperDirt; latency in seconds (boot.ghci uses 0.1)
    EngineBackend(const std::string& host, int port, double latency);
    ~EngineBackend() override;
    const char* name() const override { return "engine"; }
    bool alive() const override;
    void send(const std::string& stmt) override;
    void poll() override;
    void exclusive(const std::function<void()>& f) override;
    void highlights(std::vector<Highlight>& out) override;

    bool punch(uint32_t slots, const std::string& code, int32_t from, uint32_t& done) override;
    uint32_t punchFailed() override;
    uint32_t notes(int slot, uint32_t hold) override;
    bool requeue(uint32_t slots, bool now, uint32_t& done) override;
    bool clock(int32_t& cycle, float& part, float& cps) override;
    bool feed(tc::Mirror& m, bool start) override;
    const char* mirrorName(int slot) override;
    bool encodersTurned(uint32_t encoders) override;
    void encoderFreeze(int i) override;
    bool encoderPlays(int i, tc::EncoderUse& u) override;
    void setIdentities(const tc::IdentitySet* ids) override;

    struct Impl;

private:
    void fail(const std::string& why) { failed = why, addLog(why); }

    std::unique_ptr<Impl> impl_;
    // the lets, sent before each block that is evaluated (GHCi keeps them itself)
    std::string lets_;
    bool letsOpen_ = false;
};

}  // namespace proto
