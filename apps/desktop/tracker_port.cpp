// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// See tracker_port.h.
#include "tracker_port.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <algorithm>
#include <fstream>
#include <vector>

namespace desk {

namespace {

std::string firstLine(const std::string& path) {
    std::ifstream f(path);
    std::string s;
    std::getline(f, s);
    return s;
}

// The Tracker's port, "" = none. Linux names the USB device behind a port.
std::string findPort() {
    std::vector<std::string> names;
    if (DIR* d = opendir("/dev")) {
        while (const dirent* e = readdir(d)) {
            const std::string n = e->d_name;
#ifdef __APPLE__
            if (!n.compare(0, 12, "cu.usbmodem")) names.push_back(n);
#else
            if (!n.compare(0, 6, "ttyACM")) names.push_back(n);
#endif
        }
        closedir(d);
    }
    std::sort(names.begin(), names.end());
    for (const auto& n : names) {
#ifndef __APPLE__
        const std::string usb = "/sys/class/tty/" + n + "/device/../";
        if (firstLine(usb + "idVendor") != "16d0" || firstLine(usb + "idProduct") != "0e9f") continue;
#endif
        return "/dev/" + n;
    }
    return "";
}

std::string base64(const std::string& s) {
    static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < s.size(); i += 3) {
        uint32_t v = 0;
        for (size_t j = 0; j < 3; j++) v = v << 8 | (i + j < s.size() ? (uint8_t)s[i + j] : 0);
        for (size_t j = 0; j < 4; j++) out += j <= s.size() - i ? k[v >> (18 - 6 * j) & 63] : '=';
    }
    return out;
}

// Reads the port on Windows and writes what comes to its output. Exit code 3:
// no Tracker there; 4: the port can't be opened.
const char* const kWindowsReader = R"PS(
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$name = '@PORT@'
if (!$name) {
  $d = Get-CimInstance Win32_PnPEntity -Filter "PNPDeviceID LIKE 'USB\\VID_16D0&PID_0E9F%'" | Where-Object { $_.Name -match '\(COM\d+\)' } | Select-Object -First 1
  if (!$d) { exit 3 }
  $name = [regex]::Match($d.Name, 'COM\d+').Value
}
$p = New-Object System.IO.Ports.SerialPort $name, 115200
$p.DtrEnable = $true
$p.RtsEnable = $true
$p.ReadBufferSize = 65536
$p.ReadTimeout = 1000
try { $p.Open() } catch { exit 4 }
$o = [Console]::OpenStandardOutput()
$b = New-Object byte[] 4096
$quiet = 0; $any = $false
while ($true) {
  $n = 0
  try { $n = $p.BaseStream.Read($b, 0, 4096) }
  catch { if ($_.Exception.GetBaseException() -isnot [TimeoutException]) { exit 5 } }
  # a port that went away may only ever time out: let go of it, or its name stays taken
  if ($n -gt 0) { $quiet = 0; $any = $true }
  elseif (++$quiet -ge 3 -and ($any -or [System.IO.Ports.SerialPort]::GetPortNames() -notcontains $name)) { exit 5 }
  if ($n -gt 0) { $o.Write($b, 0, $n); $o.Flush() }
}
)PS";

}  // namespace

TrackerPort::TrackerPort(const std::string& name, bool wsl, std::function<void(const uint8_t*, int)> got, std::function<void()> lost)
    : name_(name), wsl_(wsl), got_(std::move(got)), lost_(std::move(lost)), thread_([this] { run(); }) {}

TrackerPort::~TrackerPort() {
    quit_ = true;
    thread_.join();
}

std::string TrackerPort::status() const {
    std::lock_guard<std::mutex> g(mu_);
    return status_;
}

void TrackerPort::say(const std::string& s) {
    std::lock_guard<std::mutex> g(mu_);
    if (s != status_ && !s.empty()) fprintf(stderr, "%s\n", s.c_str());
    status_ = s;
}

int TrackerPort::openWindows(std::string& why) {
    std::string script = kWindowsReader;
    std::string port;
    for (char c : name_)
        if (isalnum((unsigned char)c)) port += c;
    script.replace(script.find("@PORT@"), 6, port);
    std::string wide;  // -EncodedCommand: UTF-16 in base64, so nothing needs quoting
    for (char c : script) wide += c, wide += '\0';
    const std::string code = base64(wide);
    int fd[2];
    if (pipe(fd) != 0) return -1;
    const pid_t pid = fork();
    if (pid == 0) {
        dup2(fd[1], 1);
        close(fd[0]);
        close(fd[1]);
        const int null = open("/dev/null", O_RDWR);
        dup2(null, 0);
        dup2(null, 2);
        if (chdir("/mnt/c") != 0) {}  // (a Linux folder makes Windows programs complain)
        const char* const args[] = {"powershell.exe", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-EncodedCommand", code.c_str(), nullptr};
        execvp(args[0], (char* const*)args);
        execv("/mnt/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe", (char* const*)args);
        _exit(127);
    }
    close(fd[1]);
    if (pid < 0) return close(fd[0]), -1;
    fcntl(fd[0], F_SETFD, FD_CLOEXEC);
    child_ = pid;
    why = "Waiting for the Tracker: connect it with USB";  // (said if it ends without a byte)
    return fd[0];
}

int TrackerPort::openPort(std::string& why) {
    std::string path = name_;
    if (path.empty()) path = findPort();
    if (wsl_ && (path.empty() || path[0] != '/')) return openWindows(why);
    if (path.empty()) {
        why = "Waiting for the Tracker: connect it with USB";
        return -1;
    }
    const int fd = open(path.c_str(), O_RDONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        why = "Can't open " + path + ": " + strerror(errno);
        if (errno == EACCES) why += " (add yourself to the group dialout)";
        return -1;
    }
    termios t;
    if (tcgetattr(fd, &t) == 0) {
        cfmakeraw(&t);
        cfsetspeed(&t, B115200);
        t.c_cflag |= CLOCAL | CREAD | HUPCL;
        tcsetattr(fd, TCSANOW, &t);
        int on = TIOCM_DTR | TIOCM_RTS;  // "someone listens": the Tracker starts to send
        ioctl(fd, TIOCMBIS, &on);
    }
    return fd;
}

void TrackerPort::run() {
    std::vector<uint8_t> buf(16384);
    say("Looking for the Tracker ...");
    while (!quit_) {
        std::string why;
        const int fd = openPort(why);
        bool any = false;
        int quiet = 0;
        while (fd >= 0 && !quit_) {
            pollfd p{fd, POLLIN, 0};
            if (poll(&p, 1, 100) == 0) {
                // the clock comes 25 times a second: silence is a pulled cable
                // that wasn't told of
                quiet++;
                if (any && quiet >= 30) break;
                if (!any && quiet == 80) say("The Tracker is there, but sends nothing. The mirror needs Tracker Cycles 1.2 on it");
                continue;
            }
            quiet = 0;
            const ssize_t n = read(fd, buf.data(), buf.size());
            if (n < 0 && (errno == EAGAIN || errno == EINTR)) continue;
            if (n <= 0) break;
            any = true;
            connected_ = true;
            say("");
            got_(buf.data(), (int)n);
        }
        if (fd >= 0) close(fd);
        int status = 0;
        if (child_ > 0) {
            kill(child_, SIGTERM);
            waitpid(child_, &status, 0);
            child_ = -1;
            if (WIFEXITED(status) && WEXITSTATUS(status) == 4) why = "The Tracker's port is in use by another program";
            if (WIFEXITED(status) && WEXITSTATUS(status) == 127) why = "Can't start powershell.exe, which reads the Tracker's port on Windows";
        }
        if (connected_) lost_();
        connected_ = false;
        if (quit_) break;
        say(any || why.empty() ? "The Tracker is gone: waiting for it" : why);
        for (int i = 0; i < 10 && !quit_; i++) usleep(100000);
    }
}

}  // namespace desk
