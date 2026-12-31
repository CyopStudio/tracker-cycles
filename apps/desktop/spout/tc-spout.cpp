// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// The projector view as a Spout sender (docs/tidal_mirror.md), for
// TouchDesigner, Resolume, OBS ... : a small Windows program the app starts
// (from WSL too, which can't share textures itself) and writes its frames to.
//
//   tc-spout.exe [sender name]     frames on stdin, until it ends
//
// A frame (little-endian): "TCSF", u32 width, u32 height, u32 runs, then runs
// of { u32 pixels, u32 0xAARRGGBB }: most of the picture is one colour, so this
// is a small part of it. The alpha is multiplied in.
//
// Written for Spout 2's documented way of finding senders, without its SDK: a
// shared Direct3D 11 texture; its handle and size in a file mapping of the
// sender's name; the names in "SpoutSenderNames", the one receivers take
// first in "ActiveSenderName"; a mutex around the texture and a semaphore that
// counts its frames.
#include <windows.h>
#include <d3d11.h>
#include <fcntl.h>
#include <io.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

namespace {

constexpr int kNameLen = 256, kMaxSenders = 64;

struct SharedTextureInfo {  // the mapping of the sender's name
    uint32_t shareHandle, width, height, format, usage;
    uint8_t description[256];
    uint32_t partnerId;
};
static_assert(sizeof(SharedTextureInfo) == 280, "Spout's layout");

// A named mapping and the mutex that guards it.
struct Shared {
    HANDLE map = nullptr, mutex = nullptr;
    char* data = nullptr;
    bool open(const std::string& name, DWORD size) {
        map = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, name.c_str());
        if (!map) return false;
        data = (char*)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
        mutex = CreateMutexA(nullptr, FALSE, (name + "_mutex").c_str());
        return data && mutex;
    }
    template <class F>
    void with(F f) {
        if (!data) return;
        const DWORD r = WaitForSingleObject(mutex, 1000);
        if (r != WAIT_OBJECT_0 && r != WAIT_ABANDONED) return;
        f(data);
        ReleaseMutex(mutex);
    }
    void close() {
        if (data) UnmapViewOfFile(data);
        if (map) CloseHandle(map);
        if (mutex) CloseHandle(mutex);
        data = nullptr;
        map = mutex = nullptr;
    }
};

struct Sender {
    std::string name;
    Shared names, active, info;
    int maxSenders = kMaxSenders;
    HANDLE access = nullptr, count = nullptr;
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    ID3D11Texture2D* tex = nullptr;
    uint32_t w = 0, h = 0;

    bool start(const std::string& n) {
        name = n;
        HRESULT hr = E_FAIL;
        for (D3D_DRIVER_TYPE t : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
            hr = D3D11CreateDevice(nullptr, t, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx);
            if (SUCCEEDED(hr)) break;
        }
        if (FAILED(hr)) return fprintf(stderr, "tc-spout: no Direct3D 11 (%08lx)\n", (unsigned long)hr), false;
        HKEY key;  // Spout's own setting
        if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Leading Edge\\Spout", 0, KEY_READ, &key) == ERROR_SUCCESS) {
            DWORD v = 0, size = sizeof v, type = 0;
            if (RegQueryValueExA(key, "MaxSenders", nullptr, &type, (BYTE*)&v, &size) == ERROR_SUCCESS && type == REG_DWORD && v > 0 && v < 4096)
                maxSenders = (int)v;
            RegCloseKey(key);
        }
        if (!names.open("SpoutSenderNames", (DWORD)(maxSenders * kNameLen)) || !active.open("ActiveSenderName", kNameLen))
            return fprintf(stderr, "tc-spout: can't share the sender's name\n"), false;
        MEMORY_BASIC_INFORMATION m;  // made by another sender: its size counts
        if (VirtualQuery(names.data, &m, sizeof m) && (int)(m.RegionSize / kNameLen) < maxSenders) maxSenders = (int)(m.RegionSize / kNameLen);
        // a name of its own: "Tracker Cycles", "Tracker Cycles_1" ...
        for (int i = 1; i < 100 && exists(name); i++) name = n + "_" + std::to_string(i);
        access = CreateMutexA(nullptr, FALSE, (name + "_SpoutAccessMutex").c_str());
        count = CreateSemaphoreA(nullptr, 1, LONG_MAX, (name + "_Count_Semaphore").c_str());
        return true;
    }
    static bool exists(const std::string& n) {
        const HANDLE f = OpenFileMappingA(FILE_MAP_READ, FALSE, n.c_str());
        if (f) CloseHandle(f);
        return f != nullptr;
    }

    // The names lie packed, the first empty one ends the list.
    void enlist(bool in) {
        names.with([&](char* d) {
            std::vector<std::string> all;
            for (int i = 0; i < maxSenders && d[i * kNameLen]; i++) {
                const std::string s(d + i * kNameLen, strnlen(d + i * kNameLen, kNameLen - 1));
                if (s != name) all.push_back(s);
            }
            if (in && (int)all.size() < maxSenders) all.push_back(name);
            memset(d, 0, (size_t)maxSenders * kNameLen);
            for (size_t i = 0; i < all.size(); i++) memcpy(d + i * kNameLen, all[i].c_str(), all[i].size());
            const std::string next = all.empty() ? "" : all[0];
            active.with([&](char* a) {
                if (in ? a[0] && exists(a) : name != a) return;  // another one's turn stays
                memset(a, 0, kNameLen);
                const std::string& to = in ? name : next;
                memcpy(a, to.c_str(), to.size());
            });
        });
    }

    bool size(uint32_t nw, uint32_t nh) {
        if (tex && nw == w && nh == h) return true;
        if (tex) tex->Release();
        tex = nullptr;
        D3D11_TEXTURE2D_DESC d{};
        d.Width = nw;
        d.Height = nh;
        d.MipLevels = d.ArraySize = 1;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        d.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
        HRESULT hr = dev->CreateTexture2D(&d, nullptr, &tex);
        IDXGIResource* res = nullptr;
        HANDLE share = nullptr;
        if (SUCCEEDED(hr)) hr = tex->QueryInterface(__uuidof(IDXGIResource), (void**)&res);
        if (SUCCEEDED(hr)) hr = res->GetSharedHandle(&share);
        if (res) res->Release();
        if (FAILED(hr) || !share) return fprintf(stderr, "tc-spout: can't share a texture (%08lx)\n", (unsigned long)hr), false;
        w = nw;
        h = nh;
        const bool first = !info.data;
        if (first && !info.open(name, sizeof(SharedTextureInfo))) return false;
        info.with([&](char* p) {
            SharedTextureInfo i{};
            i.shareHandle = (uint32_t)(uintptr_t)share;
            i.width = w;
            i.height = h;
            i.format = (uint32_t)d.Format;
            char path[256] = {};  // where this program is
            GetModuleFileNameA(nullptr, path, sizeof path - 1);
            memcpy(i.description, path, sizeof path);
            memcpy(p, &i, sizeof i);
        });
        if (first) enlist(true);
        return true;
    }

    void show(const std::vector<uint32_t>& px) {
        if (access) WaitForSingleObject(access, 67);
        ctx->UpdateSubresource(tex, 0, nullptr, px.data(), w * 4, 0);
        ctx->Flush();
        if (access) ReleaseMutex(access);
        if (count) ReleaseSemaphore(count, 1, nullptr);
    }

    void stop() {
        enlist(false);
        info.close();
        if (tex) tex->Release();
        if (access) CloseHandle(access);
        if (count) CloseHandle(count);
        names.close();
        active.close();
        if (ctx) ctx->Release();
        if (dev) dev->Release();
    }
};

bool get(void* to, size_t n) { return fread(to, 1, n, stdin) == n; }

}  // namespace

int main(int argc, char** argv) {
    _setmode(_fileno(stdin), _O_BINARY);
    Sender s;
    if (!s.start(argc > 1 && argv[1][0] ? std::string(argv[1]).substr(0, 200) : "Tracker Cycles")) return 1;
    std::vector<uint32_t> px, runs;
    int result = 0;
    for (;;) {
        char magic[4];
        uint32_t head[3];
        if (!get(magic, 4)) break;  // the app is gone
        if (memcmp(magic, "TCSF", 4) || !get(head, sizeof head) || !head[0] || !head[1] || head[0] > 8192 || head[1] > 8192 ||
            head[2] > head[0] * head[1]) {
            result = 2;
            break;
        }
        px.resize((size_t)head[0] * head[1]);
        runs.resize((size_t)head[2] * 2);
        if (!get(runs.data(), runs.size() * 4)) break;
        size_t at = 0;
        for (size_t i = 0; i < runs.size(); i += 2)
            for (uint32_t k = 0; k < runs[i] && at < px.size(); k++) px[at++] = runs[i + 1];
        if (!s.size(head[0], head[1])) {
            result = 1;
            break;
        }
        s.show(px);
    }
    s.stop();
    return result;
}
