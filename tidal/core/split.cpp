// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Two-channel MIDI devices: n1 / n2 halves (split.h).
#include "split.h"

#include <string.h>

#include <initializer_list>

#include "engine.h"
#include "library.h"

namespace tc {

namespace {

// an App of the control `name` (`n2 "0 7"`)
bool isControlApp(const Program& p, uint16_t x, const char* name) {
    const Node& n = p.at(x);
    if (n.kind != Kind::App || !n.first) return false;
    const Node& f = p.at(n.first);
    return f.kind == Kind::Fn && !strcmp(lib((int)f.a).name, name);
}

int findApps(const Program& p, uint16_t x, const char* name, uint16_t* out, int cap, int depth = 0) {
    if (!x || depth > 64) return 0;
    if (isControlApp(p, x, name)) {
        if (cap > 0) out[0] = x;
        return cap > 0 ? 1 : 0;
    }
    int n = 0;
    for (uint16_t c = p.at(x).first; c; c = p.at(c).next) n += findApps(p, c, name, out + n, cap - n, depth + 1);
    return n;
}

// Take the control apps `name` out of the tree at `root`: an operand of an
// operator leaves the other operand in the operator's place; a list
// element leaves the rest of the list. Returns the new root, or 0 if one
// can't be taken out (the tree is then unchanged up to that one).
uint16_t removeApps(Program& p, uint16_t root, const char* name, const char** why) {
    uint16_t apps[32];
    const int n = findApps(p, root, name, apps, 32);
    for (int i = 0; i < n; i++) {
        const uint16_t x = apps[i];
        if (x == root) {
            if (why) *why = "a block of only n1 / n2: nothing is left for the other half";
            return 0;
        }
        const uint16_t parent = p.parentOf(x);
        Node& pn = p.at(parent);
        if (pn.kind == Kind::Op && p.childCount(parent) == 2) {
            const uint16_t other = pn.first == x ? p.at(x).next : pn.first;
            // unlink both operands, then put `other` where the operator was
            pn.first = x;
            p.at(x).next = 0;
            if (parent == root) {
                p.at(other).next = 0;
                root = other;
            } else {
                p.at(other).next = 0;
                p.replace(parent, other);
            }
            p.at(parent).first = x;
            p.freeTree(parent);  // the operator and the removed app
        } else if (pn.kind == Kind::List && p.childCount(parent) > 1) {
            const uint16_t prev = p.prevSibling(x);
            if (prev) p.at(prev).next = p.at(x).next;
            else pn.first = p.at(x).next;
            p.at(x).next = 0;
            p.freeTree(x);
        } else {
            if (why) *why = "n1 / n2 must be joined with # (or be stack voices) to play on two channels";
            return 0;
        }
    }
    return root;
}

void walkExcept(const Program& p, uint16_t n, const char* skip, uint16_t* out, int cap, int& cnt) {
    for (; n; n = p.at(n).next) {
        if (isControlApp(p, n, skip)) continue;
        if (isStepAtom(p.at(n).kind)) {
            if (cnt < cap) out[cnt] = n;
            cnt++;
        }
        walkExcept(p, p.at(n).first, skip, out, cap, cnt);
    }
}

}  // namespace

const char* splitIssue(const Program& p, uint16_t root) {
    if (!usesN2(p, root)) return nullptr;
    for (const char* name : {"n1", "n2"}) {
        uint16_t apps[32];
        const int n = findApps(p, root, name, apps, 32);
        for (int i = 0; i < n; i++) {
            if (apps[i] == root) return "a block of only n1 / n2: nothing is left for the other half";
            const uint16_t parent = p.parentOf(apps[i]);
            const Node& pn = p.at(parent);
            if (!((pn.kind == Kind::Op && p.childCount(parent) == 2) || (pn.kind == Kind::List && p.childCount(parent) > 1)))
                return "n1 / n2 must be joined with # (or be stack voices) to play on two channels";
        }
    }
    return nullptr;
}

bool usesN2(const Program& p, uint16_t root) {
    uint16_t x;
    return root && findApps(p, root, "n2", &x, 1) > 0;
}

uint16_t splitTwoChannel(Program& live, uint16_t root, const char** why) {
    if (!usesN2(live, root)) return root;
    const int stackId = libFind("stack", 5);
    if (stackId < 0) return root;
    const uint16_t b = live.copyTree(live, root);
    if (!b) return 0;
    // both halves first on copies, so a refusal leaves `root` as it was
    const uint16_t a = live.copyTree(live, root);
    if (!a) {
        live.freeTree(b);
        return 0;
    }
    const uint16_t ra = removeApps(live, a, "n2", why);
    const uint16_t rb = ra ? removeApps(live, b, "n1", why) : 0;
    if (!ra || !rb) {  // can't take them apart: play the block unsplit
        live.freeTree(ra ? ra : a);
        live.freeTree(rb ? rb : b);
        return root;
    }
    const uint16_t app = live.alloc(Kind::App), fn = live.alloc(Kind::Fn), list = live.alloc(Kind::List);
    if (!app || !fn || !list) {
        for (uint16_t x : {app, fn, list, ra, rb})
            if (x) live.freeTree(x);
        return 0;
    }
    live.at(fn).a = (uint32_t)stackId;
    const uint16_t type = live.at(root).type;
    live.at(app).type = type;
    live.at(list).type = type;
    live.appendChild(list, ra);
    live.appendChild(list, rb);
    live.appendChild(app, fn);
    live.appendChild(app, list);
    live.freeTree(root);
    return app;
}

int splitAtomOrder(const Program& p, uint16_t root, uint16_t* out, int cap) {
    if (!root) return 0;
    int cnt = 0;
    for (const char* skip : {"n2", "n1"}) {
        if (isControlApp(p, root, skip)) continue;
        if (isStepAtom(p.at(root).kind)) {
            if (cnt < cap) out[cnt] = root;
            cnt++;
        }
        walkExcept(p, p.at(root).first, skip, out, cap, cnt);
    }
    return cnt < cap ? cnt : cap;
}

int liveAtomOrder(const Program& p, uint16_t root, uint16_t* out, int cap) {
    return usesN2(p, root) && !splitIssue(p, root) ? splitAtomOrder(p, root, out, cap) : atomOrder(p, root, out, cap);
}

}  // namespace tc
