// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
#include "backend.h"
#include "split.h"

#include <stdio.h>
#include <string.h>

#include <chrono>
#include <thread>

namespace proto {

uint32_t stmtHash(const std::string& stmt) {
    size_t a = stmt.find_first_not_of(" \t\n"), b = stmt.find_last_not_of(" \t\n");
    uint32_t h = 2166136261u;
    if (a == std::string::npos) return h;
    for (size_t i = a; i <= b; i++) h = (h ^ (uint8_t)stmt[i]) * 16777619u;
    return h;
}

double steadySeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void atomOrder(const tc::Program& p, uint16_t root, std::vector<uint16_t>& out, bool asSplit) {
    static uint16_t buf[tc::kMaxNodes];
    // asSplit: an editor block with n2, as its split live copy lists its steps
    const int n = asSplit ? tc::liveAtomOrder(p, root, buf, tc::kMaxNodes) : tc::atomOrder(p, root, buf, tc::kMaxNodes);
    out.insert(out.end(), buf, buf + n);
}

void Backend::addLog(const std::string& line) {
    log.push_back(line);
    while (log.size() > 200) log.pop_front();
}

void PrintBackend::send(const std::string& stmt) {
    if (stdout_) printf("> %s\n", stmt.c_str());
    addLog("> " + stmt);
}

GhciBackend::GhciBackend(const std::string& ghci, const std::string& boot) {
    if (child_.start({ghci, "-ghci-script", boot}, Child::kIn | Child::kOut | Child::kErr)) addLog("started " + ghci + " -ghci-script " + boot);
    else addLog("could not start " + ghci);
}

GhciBackend::~GhciBackend() {
    if (!child_.started()) return;
    const char* q = ":quit\n";
    child_.write(q, strlen(q));
    child_.closeIn();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    child_.stop();
}

bool GhciBackend::alive() const { return child_.started() && !child_.ended(); }

void GhciBackend::send(const std::string& stmt) {
    addLog("> " + stmt);
    if (!child_.started()) return;
    const std::string line = stmt + "\n";
    if (!child_.write(line.data(), line.size())) addLog("GHCi has stopped");
}

void GhciBackend::poll() {
    char buf[4096];
    for (int n; (n = child_.read(buf, sizeof buf)) > 0;) partial_.append(buf, (size_t)n);
    size_t nl;
    while ((nl = partial_.find('\n')) != std::string::npos) {
        std::string line = partial_.substr(0, nl);
        partial_.erase(0, nl + 1);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) addLog(line);
    }
}

}  // namespace proto
