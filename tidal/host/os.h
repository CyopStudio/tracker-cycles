// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// What Linux and Windows do differently: programs we start, sockets, paths.
// Paths have forward slashes everywhere in the app, on Windows too (it takes
// them), and are UTF-8 there (apps/desktop/windows/app.manifest).
#pragma once
#ifdef _WIN32
#ifndef NOGDI
#define NOGDI  // its Arc is our Arc
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

#include <stdint.h>

#include <string>
#include <vector>

namespace proto {

// A program we start, with pipes to it. Windows: without a console window.
class Child {
public:
    enum Pipes { kIn = 1, kOut = 2, kErr = 4 };  // kErr: with kOut, its errors come there too
    Child() = default;
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;
    ~Child();  // closes the pipes; doesn't wait
    // args[0]: a path, or a name on the PATH. False: it can't start (Linux
    // finds that out later: exit code 127)
    bool start(const std::vector<std::string>& args, int pipes);
    bool started() const { return proc_ != kNone; }
    int read(char* b, int size);  // never waits: bytes, 0 = its end, -1 = nothing now
    bool write(const char* b, size_t n);  // all of it; waits until it is taken
    void closeIn();
    bool ended();  // true: `code` is its exit code, -1 = it was stopped or crashed
    void wait();   // until it has ended
    void stop();   // now, and waits
    int code = -1;

private:
    static constexpr intptr_t kNone = -1;
    intptr_t proc_ = kNone, in_ = kNone, out_ = kNone;
    void closeOut();
};

// A UDP socket to an address; -1 = none
int udpSocket(const std::string& host, int port, sockaddr_storage& addr, socklen_t& len);
void closeSocket(int s);
void dontWait(int s);  // recv() returns at once

std::string slashes(std::string path);  // Windows: \ -> /; else as it is
std::string fullPath(const std::string& path);  // of something that is there; else as it is
bool makeDir(const std::string& path);  // one level
bool replaceFile(const std::string& from, const std::string& to);  // rename, over what is there

#ifdef _WIN32
std::string knownFolder(bool documents);  // Documents, or %LOCALAPPDATA%
#endif

}  // namespace proto
