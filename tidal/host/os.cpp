// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See os.h.
#include "os.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#include <shlobj.h>
#else
#include <sys/wait.h>
#endif

namespace proto {

#ifdef _WIN32

namespace {
HANDLE handle(intptr_t h) { return (HANDLE)h; }

// one argument as CommandLineToArgvW and the C runtime read it back
std::string quoted(const std::string& a) {
    if (!a.empty() && a.find_first_of(" \t\n\v\"") == std::string::npos) return a;
    std::string s = "\"";
    size_t back = 0;
    for (char c : a) {
        if (c == '\\') {
            back++;
            continue;
        }
        s.append(c == '"' ? back * 2 + 1 : back, '\\');
        back = 0;
        s += c;
    }
    s.append(back * 2, '\\');
    return s + "\"";
}

struct Sockets {  // Windows wants to be told first
    Sockets() {
        WSADATA d;
        WSAStartup(MAKEWORD(2, 2), &d);
    }
};
}  // namespace

Child::~Child() {
    closeIn();
    closeOut();
    if (started()) CloseHandle(handle(proc_));
}

bool Child::start(const std::vector<std::string>& args, int pipes) {
    if (started()) return false;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE inR = nullptr, inW = nullptr, outR = nullptr, outW = nullptr;
    HANDLE nul = CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    bool ok = !(pipes & kIn) || CreatePipe(&inR, &inW, &sa, 1 << 16);
    ok = ok && (!(pipes & kOut) || CreatePipe(&outR, &outW, &sa, 1 << 16));
    PROCESS_INFORMATION pi{};
    if (ok) {
        // our ends stay ours: a child that held them would keep the pipe open
        if (inW) SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
        if (outR) SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOA si{};
        si.cb = sizeof si;
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = inR ? inR : nul;
        si.hStdOutput = outW ? outW : nul;
        si.hStdError = outW && (pipes & kErr) ? outW : nul;
        std::string line;
        for (const auto& a : args) line += (line.empty() ? "" : " ") + quoted(a);
        ok = CreateProcessA(nullptr, &line[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    }
    for (HANDLE h : {inR, outW, nul})
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
    if (!ok) {
        if (inW) CloseHandle(inW);
        if (outR) CloseHandle(outR);
        return false;
    }
    CloseHandle(pi.hThread);
    proc_ = (intptr_t)pi.hProcess;
    if (inW) in_ = (intptr_t)inW;
    if (outR) out_ = (intptr_t)outR;
    return true;
}

int Child::read(char* b, int size) {
    if (out_ == kNone) return 0;
    DWORD n = 0;
    if (!PeekNamedPipe(handle(out_), nullptr, 0, nullptr, &n, nullptr)) return 0;  // closed, and all of it read
    if (!n) return -1;
    if (!ReadFile(handle(out_), b, n < (DWORD)size ? n : (DWORD)size, &n, nullptr)) return 0;
    return (int)n;
}

bool Child::write(const char* b, size_t n) {
    while (in_ != kNone && n > 0) {
        DWORD k = 0;
        if (!WriteFile(handle(in_), b, (DWORD)n, &k, nullptr) || !k) return false;
        b += k;
        n -= k;
    }
    return in_ != kNone;
}

void Child::closeIn() {
    if (in_ != kNone) CloseHandle(handle(in_));
    in_ = kNone;
}
void Child::closeOut() {
    if (out_ != kNone) CloseHandle(handle(out_));
    out_ = kNone;
}

bool Child::ended() {
    if (!started()) return true;
    if (WaitForSingleObject(handle(proc_), 0) != WAIT_OBJECT_0) return false;
    DWORD c = 0;
    GetExitCodeProcess(handle(proc_), &c);
    code = c < 256 ? (int)c : -1;
    CloseHandle(handle(proc_));
    proc_ = kNone;
    return true;
}

void Child::wait() {
    if (started()) WaitForSingleObject(handle(proc_), INFINITE);
    ended();
}

void Child::stop() {
    if (ended()) return;
    TerminateProcess(handle(proc_), 0xC000013A);
    wait();
}

void closeSocket(int s) { closesocket((SOCKET)s); }
void dontWait(int s) {
    u_long on = 1;
    ioctlsocket((SOCKET)s, FIONBIO, &on);
}

std::string slashes(std::string p) {
    for (char& c : p)
        if (c == '\\') c = '/';
    return p;
}

std::string fullPath(const std::string& path) {
    char b[4096];
    // ("C:" alone is where that drive was last; the app means its root)
    const std::string p = path.size() == 2 && path[1] == ':' ? path + "/" : path;
    if (GetFileAttributesA(p.c_str()) == INVALID_FILE_ATTRIBUTES || !_fullpath(b, p.c_str(), sizeof b)) return path;
    std::string s = slashes(b);
    while (s.size() > 1 && s.back() == '/') s.pop_back();
    return s;
}

bool makeDir(const std::string& path) { return _mkdir(path.c_str()) == 0; }

bool replaceFile(const std::string& from, const std::string& to) {
    return MoveFileExA(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

std::string knownFolder(bool documents) {
    char b[MAX_PATH];
    if (SHGetFolderPathA(nullptr, documents ? CSIDL_PERSONAL : CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, b) != S_OK) return "";
    return slashes(b);
}

#else  // Linux, macOS

Child::~Child() {
    closeIn();
    closeOut();
}

bool Child::start(const std::vector<std::string>& args, int pipes) {
    if (started()) return false;
    int in[2] = {-1, -1}, out[2] = {-1, -1};
    auto closeAll = [&] {
        for (int f : {in[0], in[1], out[0], out[1]})
            if (f >= 0) close(f);
    };
    if (((pipes & kIn) && pipe(in) != 0) || ((pipes & kOut) && pipe(out) != 0)) return closeAll(), false;
    for (int f : {in[0], in[1], out[0], out[1]})
        if (f >= 0) fcntl(f, F_SETFD, FD_CLOEXEC);
    std::vector<char*> argv;
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    const pid_t pid = fork();
    if (pid == 0) {
        if (pipes & kIn) dup2(in[0], 0);
        if (pipes & kOut) dup2(out[1], 1);
        if ((pipes & kOut) && (pipes & kErr)) dup2(out[1], 2);
        execvp(argv[0], argv.data());
        fprintf(stderr, "could not start %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    if (pid < 0) return closeAll(), false;
    if (in[0] >= 0) close(in[0]);
    if (out[1] >= 0) close(out[1]);
    signal(SIGPIPE, SIG_IGN);  // it may end before we write
    proc_ = pid, in_ = in[1], out_ = out[0];
    if (out_ != kNone) fcntl((int)out_, F_SETFL, fcntl((int)out_, F_GETFL) | O_NONBLOCK);
    return true;
}

int Child::read(char* b, int size) {
    if (out_ == kNone) return 0;
    const ssize_t n = ::read((int)out_, b, (size_t)size);
    return n >= 0 ? (int)n : errno == EAGAIN || errno == EINTR ? -1 : 0;
}

bool Child::write(const char* b, size_t n) {
    while (in_ != kNone && n > 0) {
        const ssize_t k = ::write((int)in_, b, n);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        b += k;
        n -= (size_t)k;
    }
    return in_ != kNone;
}

void Child::closeIn() {
    if (in_ != kNone) close((int)in_);
    in_ = kNone;
}
void Child::closeOut() {
    if (out_ != kNone) close((int)out_);
    out_ = kNone;
}

namespace {
int exitCode(int status) { return WIFEXITED(status) ? WEXITSTATUS(status) : -1; }
}  // namespace

bool Child::ended() {
    if (!started()) return true;
    int st = 0;
    if (waitpid((pid_t)proc_, &st, WNOHANG) == 0) return false;
    code = exitCode(st);
    proc_ = kNone;
    return true;
}

void Child::wait() {
    if (!started()) return;
    int st = 0;
    waitpid((pid_t)proc_, &st, 0);
    code = exitCode(st);
    proc_ = kNone;
}

void Child::stop() {
    if (ended()) return;
    kill((pid_t)proc_, SIGTERM);
    wait();
}

void closeSocket(int s) { close(s); }
void dontWait(int s) { fcntl(s, F_SETFL, O_NONBLOCK); }

std::string slashes(std::string p) { return p; }
std::string fullPath(const std::string& path) {
    char real[PATH_MAX];
    return realpath(path.c_str(), real) ? real : path;
}
bool makeDir(const std::string& path) { return mkdir(path.c_str(), 0777) == 0; }
bool replaceFile(const std::string& from, const std::string& to) { return rename(from.c_str(), to.c_str()) == 0; }

#endif

int udpSocket(const std::string& host, int port, sockaddr_storage& addr, socklen_t& len) {
#ifdef _WIN32
    static Sockets sockets;
#endif
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) return -1;
    const int s = (int)socket(res->ai_family, SOCK_DGRAM, 0);
    memcpy(&addr, res->ai_addr, res->ai_addrlen);
    len = (socklen_t)res->ai_addrlen;
    freeaddrinfo(res);
    return s;
}

}  // namespace proto
