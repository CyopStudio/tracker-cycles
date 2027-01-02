// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Scheduler, see scheduler.h and docs/tidal_scheduler.md.
#include "scheduler.h"
#include "encoders.h"
#include "library.h"
#include "mapping.h"
#include "split.h"

#include <string.h>

namespace tc {

namespace {

inline int64_t floorDiv(int64_t a, int64_t b) {  // b > 0
    int64_t q = a / b;
    return (a % b != 0 && a < 0) ? q - 1 : q;
}

inline void fence() { __atomic_thread_fence(__ATOMIC_SEQ_CST); }

// Smallest multiple of w = 1/2^j that is > c.
Q gridAfter(Q c, Q w) {
    int64_t m = qfloor(c / w);
    return qint(m + 1) * w;
}

Q launchTime(Launch l, uint32_t k, Q now) {
    switch (l) {
        case Launch::JumpMod: {
            Q kq = qint(k ? k : 1);
            return qint(qfloor(now / kq) + 1) * kq;
        }
        case Launch::JumpIn: {
            int64_t c = qfloor(now);
            if (!(qint(c) == now)) c++;
            return qint(c + k);
        }
        default: return qint(qfloor(now) + 1);
    }
}

// Keep cps denominators small so samples-per-cycle stays exact in 64 bits.
Q tameCps(Q c) {
    if (c.d <= 65536) return qnorm(c);
    int64_t n = ((int64_t)c.n * 65536 + c.d / 2) / c.d;
    return qmake(n > 0 ? n : 1, 65536);
}

}  // namespace

void Scheduler::init(Program* live, Event* buf, int cap, Mapper* mapper, Entry* storage, Hooks hooks) {
    live_ = live;
    buf_ = buf;
    bufCap_ = cap;
    mapper_ = mapper;
    hooks_ = hooks;
    cap_ = 4;
    players_ = 0;
    muted_ = 0;
    idleValid_ = false;
    idleUntil_ = 0;
    tmp_ = storage + kSlots * kRingSize;
    hasPrev_ = false;
    pendingCps_ = false;
    nextCps_ = Q{0, 1};
    memset(&stats_, 0, sizeof stats_);
    memset(notes_, 0, sizeof notes_);
    notesHeld_ = 0;
    for (int i = 0; i < kSlots; i++) {
        Slot& s = slot_[i];
        s.expr = s.next = s.punched = s.inner = 0;
        punchFailed_ = 0;
        s.pending = s.keepTrig = false;
        s.at = s.h = s.trig = Q{0, 1};
        s.failed = false;
        s.err = Error();
        ring_[i].e = storage + i * kRingSize;
        ring_[i].head = 0;
        ring_[i].tail = 0;
    }
    feedFrom();
    memset(off_, 0, sizeof off_);
    memset(nOff_, 0, sizeof nOff_);
    litSrc_ = nullptr;
    litRing_ = nullptr;
    litHead_ = litTail_ = 0;
    block_ = 0;
    hushReq_ = 0;
    hushSeen_ = 0;
    nowHead_ = nowTail_ = 0;
    rr_ = 0;
    setSampleRate(750000, 17);
}

void Scheduler::resetStats() { memset(&stats_, 0, sizeof stats_); }

void Scheduler::setSampleRate(int64_t num, int64_t den) {
    fsNum_ = num;
    fsDen_ = den;
    idleValid_ = false;
    float fs = (float)num / (float)den;
    lookahead_ = (uint32_t)(fs * 0.25f);
    lateBlocks_ = (uint32_t)(fs * 0.02f / kBlockSamples + 0.5f);
    cur_ = makeAnchor(Q{0, 1}, 0, 0.0f, Q{23, 40});  // Tidal 1.10's default 0.575
    hasPrev_ = false;
}

Scheduler::Anchor Scheduler::makeAnchor(Q c0, int64_t s0, float s0f, Q cps) const {
    Anchor a;
    a.c0 = c0;
    a.s0 = s0;
    a.s0f = s0f;
    a.cps = cps;
    a.num = fsNum_ * cps.d;
    a.den = fsDen_ * cps.n;
    return a;
}

const Scheduler::Anchor& Scheduler::anchorFor(Q cycle) const {
    return hasPrev_ && cycle < cur_.c0 ? prev_ : cur_;
}

int64_t Scheduler::sampleAtAnchor(const Anchor& a, Q cycle, float* frac) const {
    Q d = cycle - a.c0;
    int64_t k = qfloor(d);
    Q f = d - qint(k);
    // integer cycles exactly, the fraction of a cycle in float
    int64_t kn = k * a.num;
    int64_t whole = floorDiv(kn, a.den);
    int64_t rem = kn - whole * a.den;
    float x = a.s0f + (float)rem / (float)a.den + ((float)f.n / (float)f.d) * ((float)a.num / (float)a.den);
    int64_t ix = (int64_t)x;
    if ((float)ix > x) ix--;
    if (frac) *frac = x - (float)ix;
    return a.s0 + whole + ix;
}

int64_t Scheduler::sampleAt(Q cycle) const { return sampleAtAnchor(anchorFor(cycle), cycle, nullptr); }

Q Scheduler::cycleAt(int64_t sample) const {
    const Anchor& a = hasPrev_ && sample < cur_.s0 ? prev_ : cur_;
    int64_t ds = (sample - a.s0) * a.den;
    int64_t k = floorDiv(ds, a.num);
    int64_t rem = ds - k * a.num;
    int64_t g = (int64_t)((float)rem / (float)a.num * kNowGrid);
    if (g >= kNowGrid) g = kNowGrid - 1;
    return a.c0 + qint(k) + qmake(g, kNowGrid);
}

Q Scheduler::window() const {
    // largest 1/2^j cycle that lasts <= 125 ms
    const Anchor& a = cur_;
    float maxCycles = 0.125f * (float)a.cps.n / (float)a.cps.d;
    int32_t den = 1;
    while ((float)1 / (float)den > maxCycles && den < 1024) den *= 2;
    return Q{1, den};
}

Q Scheduler::nowCycle() const { return cycleAt((int64_t)block_ * kBlockSamples); }

// ---- main loop ---------------------------------------------------------------

void Scheduler::truncate(int slot, int64_t fromSample) {
    Ring& r = ring_[slot];
    if (hooks_.lock) hooks_.lock();
    uint32_t t = r.tail;
    while (t != r.head) {
        const Entry& e = r.e[(t - 1) & (kRingSize - 1)];
        if ((int64_t)e.block * kBlockSamples + e.offset < fromSample) break;
        t--;
    }
    r.tail = t;
    if (hooks_.unlock) hooks_.unlock();
    if ((int32_t)(fed_[slot] - t) > 0) {  // the mirror has some of them
        fed_[slot] = t;
        if (!(cut_ >> slot & 1) || fromSample < cutFrom_[slot]) cutFrom_[slot] = fromSample;
        cut_ |= (uint16_t)(1u << slot);
    }
}

const Entry* Scheduler::takeQueued(int i) {
    const Ring& r = ring_[i];
    if (r.tail - fed_[i] > (uint32_t)kRingSize) fed_[i] = r.tail - kRingSize;
    return fed_[i] == r.tail ? nullptr : &r.e[fed_[i]++ & (kRingSize - 1)];
}

bool Scheduler::takeCut(int i, int64_t& from) {
    if (!(cut_ >> i & 1)) return false;
    cut_ &= (uint16_t)~(1u << i);
    from = cutFrom_[i];
    return true;
}

void Scheduler::feedFrom() {
    for (int i = 0; i < kSlots; i++) fed_[i] = ring_[i].head;
    cut_ = 0;
}

void Scheduler::switchTo(int i, uint16_t root, Q at) {
    idleValid_ = false;
    Slot& s = slot_[i];
    if (s.pending && s.next) {
        if (s.punched == s.next) s.punched = 0;
        live_->freeTree(s.next);
    }
    if (!s.expr && !s.pending) s.h = at;  // idle slot: starts at `at`
    if (s.h > at) {
        truncate(i, sampleAt(at));
        s.h = at;
    }
    s.next = root;
    s.pending = true;
    s.keepTrig = false;
    s.at = at;
    s.failed = false;
}

// the link (a first / next field) to the `silence` in the tree at *link, or nullptr
static uint16_t* silenceLink(Program& p, uint16_t* link) {
    for (; *link; link = &p.at(*link).next) {
        Node& n = p.at(*link);
        if (n.kind == Kind::Fn && !strcmp(lib((int)n.a).name, "silence")) return link;
        if (uint16_t* in = silenceLink(p, &n.first)) return in;
    }
    return nullptr;
}

uint16_t findSilence(Program& p, uint16_t root) {
    uint16_t at = root;
    const uint16_t* link = silenceLink(p, &at);
    return link ? *link : 0;
}

bool Scheduler::punch(int i, const Program& tpl, uint16_t code, uint32_t lead, uint16_t* from, uint16_t* to,
                      Q notBefore) {
    Slot& s = slot_[i];
    if (!s.expr || s.pending || (!code && !s.punched)) return false;
    const uint16_t base = s.punched ? s.inner : s.expr;
    const uint16_t copy = live_->copyTree(*live_, base);
    if (!copy) return false;
    uint16_t root = copy;
    if (code) {
        root = live_->copyTree(tpl, code);
        uint16_t* link = root ? silenceLink(*live_, &live_->at(root).first) : nullptr;
        if (!link) {
            if (root) live_->freeTree(root);
            live_->freeTree(copy);
            return false;
        }
        const uint16_t arg = *link;
        live_->at(copy).next = live_->at(arg).next;
        *link = copy;
        live_->at(arg).next = 0;
        live_->freeTree(arg);
    }
    if (from) *from = base;
    if (to) *to = copy;
    Q at = cycleAt((int64_t)block_ * kBlockSamples + lead);
    if (at < notBefore) at = notBefore;
    if (at < s.at) at = s.at;  // the last switch isn't heard yet: nothing of the new expression before it
    switchTo(i, root, at);
    s.keepTrig = true;
    s.punched = code ? root : 0;
    s.inner = copy;
    return true;
}

bool Scheduler::nextStart(uint8_t chan, uint32_t& block) const {
    bool found = false;
    for (int i = 0; i < kSampleSlots; i++) {
        const Ring& r = ring_[i];
        const uint32_t t = r.tail;
        for (uint32_t h = r.head; h != t; h++) {
            const Entry& e = r.e[h & (kRingSize - 1)];
            if (e.chan != chan) continue;
            if (!found || (int32_t)(e.block - block) < 0) block = e.block;
            found = true;
            break;
        }
    }
    return found;
}

bool Scheduler::evaluate(const Program& edit, int i, Error& err, uint16_t* liveRoot) {
    uint16_t b = edit.block[i];
    uint16_t root = b ? edit.at(b).first : 0;
    Launch l = b ? blockLaunch(edit.at(b)) : Launch::Now;
    uint32_t k = b ? edit.at(b).b : 0;
    uint16_t copy = 0;
    if (root) {
        copy = live_->copyExpanded(edit, root);  // lets: their expressions in place
        // a two-channel device's n1 / n2: two halves with their own rhythm
        if (copy) {
            const uint16_t split = splitTwoChannel(*live_, copy);
            if (!split) live_->freeTree(copy);
            copy = split;
        }
        if (!copy) {
            err.set(-1, "live program full (too many nodes or strings)");
            return false;
        }
    }
    if (copy) encoderAnnotate(*live_, copy, i >= kSampleSlots);
    if (liveRoot) *liveRoot = copy;
    switchTo(i, copy, launchTime(l, k, nowCycle()));
    return true;
}

void Scheduler::silence(int i) { switchTo(i, 0, launchTime(Launch::Now, 0, nowCycle())); }

bool Scheduler::cancelSwitch(int i) {
    Slot& s = slot_[i];
    if (!s.pending) return false;
    if (s.next) live_->freeTree(s.next);
    s.next = 0;
    s.pending = false;
    idleValid_ = false;
    return true;
}

bool Scheduler::switchNow(int i, uint32_t lead) {
    Slot& s = slot_[i];
    if (!s.pending) return false;
    const Q at = cycleAt((int64_t)block_ * kBlockSamples + lead);
    if (!(at < s.at)) return true;
    idleValid_ = false;
    if (s.h > at) {
        truncate(i, sampleAt(at));
        s.h = at;
    }
    s.at = at;
    return true;
}

void Scheduler::hush() {
    idleValid_ = false;
    int64_t now = (int64_t)block_ * kBlockSamples;
    Q nowC = cycleAt(now);
    for (int i = 0; i < kSlots; i++) {
        Slot& s = slot_[i];
        truncate(i, now);
        if (s.expr) live_->freeTree(s.expr);
        if (s.pending && s.next) live_->freeTree(s.next);
        s.expr = s.next = s.punched = 0;
        s.pending = false;
        s.h = nowC;
    }
    hushReq_ = hushReq_ + 1;
}

// the pending switch happens
void Scheduler::takeNext(Slot& s) {
    if (s.punched != s.next) s.punched = 0;  // not a punch: an evaluate over one
    if (s.expr) live_->freeTree(s.expr);
    s.expr = s.next;
    s.next = 0;
    s.pending = false;
    if (!s.keepTrig) s.trig = s.at;
    s.keepTrig = false;
}

void Scheduler::restart(Q at) {
    idleValid_ = false;
    const int64_t now = (int64_t)block_ * kBlockSamples;
    cur_ = makeAnchor(at, now, 0, cps());
    hasPrev_ = pendingCps_ = false;
    for (int i = 0; i < kSlots; i++) {
        Slot& s = slot_[i];
        truncate(i, now);
        ring_[i].head = ring_[i].tail;  // (starts the cap had put off)
        if (s.pending) takeNext(s);
        s.h = s.at = s.trig = at;
    }
}

void Scheduler::setCps(Q c) {
    if (c.n <= 0 || c.d <= 0) return;
    idleValid_ = false;
    c = tameCps(c);
    if (hasPrev_) {  // one change at a time: apply after the pending one
        pendingCps_ = true;
        nextCps_ = c;
        return;
    }
    // Switch at the first window boundary after everything already queued,
    // so nothing in the rings has to be re-timed.
    Q t = nowCycle();
    for (int i = 0; i < kSlots; i++)
        if ((slot_[i].expr || slot_[i].pending) && slot_[i].h > t) t = slot_[i].h;
    t = gridAfter(t, window());
    float f;
    int64_t s = sampleAtAnchor(cur_, t, &f);
    prev_ = cur_;
    cur_ = makeAnchor(t, s, f, c);
    hasPrev_ = true;
}

void Scheduler::retireAnchor() {
    if (!hasPrev_ || (int64_t)block_ * kBlockSamples < cur_.s0) return;
    hasPrev_ = false;
    if (pendingCps_) {
        pendingCps_ = false;
        setCps(nextCps_);
    }
}

// After update() queued every slot up to the lookahead: the first block at
// which one needs a query again (its horizon - lookahead; cycleAt() rounds
// down, so update() might still find nothing then, never miss work), or a
// cps anchor retires.
void Scheduler::setIdle() {
    const int64_t now = (int64_t)block_ * kBlockSamples;
    int64_t until = now + (int64_t)lookahead_ + (int64_t)kBlockSamples * 4096;  // re-check now and then
    for (int i = 0; i < kSlots; i++) {
        const Slot& s = slot_[i];
        if (!s.expr && !s.pending) continue;
        int64_t need = sampleAt(s.h) - (int64_t)lookahead_;
        if (need < until) until = need;
    }
    if (hasPrev_ && cur_.s0 < until) until = cur_.s0;
    if (until <= now) return;
    idleUntil_ = (uint32_t)(until / kBlockSamples);
    idleValid_ = true;
}

void Scheduler::fail(int i, const char* msg) {
    Slot& s = slot_[i];
    s.err = Error();
    s.err.set(-1, "%s", msg);
    if (s.expr && s.punched == s.expr && s.inner != s.expr) {
        // too much with the punch: the plain pattern inside it plays on (as
        // a punch of nothing, for the owner of the punch to take off)
        if (const uint16_t gap = live_->alloc(Kind::MRest)) {
            live_->replace(s.inner, gap);
            live_->freeTree(s.expr);
            s.expr = s.punched = s.inner;
            punchFailed_ |= 1u << i;
            return;
        }
    }
    s.failed = true;
    if (s.punched == s.expr) s.punched = 0;
    if (s.expr) live_->freeTree(s.expr);
    s.expr = 0;
}

// t in 1/32 cycles, rounded down or up
static __attribute__((noinline)) int32_t step32(Q t, bool up) {
    return (int32_t)(((int64_t)t.n * 32 + (up ? t.d - 1 : 0)) / t.d);
}

// Query [s, e) of slot i into its ring. False: the ring has no room yet
// (try later) or the slot failed.
bool Scheduler::queryWindow(int i, Q s, Q e) {
    Slot& sl = slot_[i];
    Ring& r = ring_[i];
    Q minSpan = window() / qint(64);
    int keyNudge = controlKey("nudge");
    float fs = (float)fsNum_ / (float)fsDen_;
    for (;;) {
        Error err;
        stats_.queries++;
        mapper_->begin(i);
        setQueryTrigger(sl.trig);
        int n = queryPattern(*live_, sl.expr, Arc{s, e}, buf_, bufCap_, err);
        setQueryTrigger(Q{0, 1});
        bool tooMany = n < 0;
        int cnt = 0;
        uint32_t starts = 0;
        const Anchor& a = anchorFor(s);
        float spc = (float)a.num / (float)a.den;
        for (int j = 0; j < n && !tooMany; j++) {
            const Event& ev = buf_[j];
            if (!ev.hasWhole || !(ev.whole.s == ev.part.s)) continue;
            if (cnt == kRingSize) {
                tooMany = true;
                break;
            }
            float frac;
            int64_t smp = sampleAtAnchor(a, ev.whole.s, &frac);
            if (ev.isMap)
                for (int c = 0; c < ev.nctl; c++)
                    if (ev.ctl[c].key == keyNudge) {
                        float sh = frac + ev.ctl[c].f * fs;
                        int64_t ish = (int64_t)sh;
                        if ((float)ish > sh) ish--;
                        smp += ish;
                    }
            Q len = ev.whole.e - ev.whole.s;
            Entry& out = tmp_[cnt];
            memset(&out, 0, sizeof out);
            const float lenSamples = (float)len.n / (float)len.d * spc;
            if (!mapper_->map(*live_, i, ev, spc, lenSamples, out)) continue;
            starts |= 1u << (step32(ev.whole.s, false) & 31);
            out.block = (uint32_t)(smp / kBlockSamples);
            out.offset = (uint8_t)(smp % kBlockSamples);
            if (litSrc_) {  // its source steps, by its index before the sort (pad[0])
                uint16_t* row = litSrc_ + (kSlots * kRingSize + cnt) * kLitRow;
                out.pad[0] = (uint8_t)cnt;
                for (int k = 0; k < kLitRow; k++) row[k] = 0;
#if TC_EVENT_SRC
                for (int k = 0; k < ev.nsrc && k < kLitSrc; k++) row[k] = ev.src[k];
                for (int k = 0; k < ev.nfn; k++) row[kLitSrc + k] = ev.fn[k];
                const float blocks = lenSamples / (float)kBlockSamples;
                row[kLitRow - 1] = blocks < 65535.0f ? (uint16_t)blocks : 65535;
#endif
            }
            // stable insertion sort by time (pattern order for ties)
            int p = cnt++;
            Entry tmp = out;
            while (p > 0 && (tmp_[p - 1].block > tmp.block ||
                             (tmp_[p - 1].block == tmp.block && tmp_[p - 1].offset > tmp.offset))) {
                tmp_[p] = tmp_[p - 1];
                p--;
            }
            tmp_[p] = tmp;
        }
        if (tooMany || (uint32_t)cnt > r.space()) {
            if (tooMany || cnt > kRingSize / 2) {
                Q half = (e - s) / qint(2);
                if (!(half < minSpan)) {  // retry with half the window
                    e = s + half;
                    stats_.splits++;
                    continue;
                }
                fail(i, n < 0 ? err.msg : "too many events in one window");
                return false;
            }
            return false;  // wait for the interrupt to drain the ring
        }
        mapper_->commit(i, tmp_, cnt);
        uint32_t t = r.tail;
        for (int j = 0; j < cnt; j++) r.e[(t + j) & (kRingSize - 1)] = tmp_[j];
        if (litSrc_)
            for (int j = 0; j < cnt; j++) {
                const uint16_t* from = litSrc_ + (kSlots * kRingSize + tmp_[j].pad[0]) * kLitRow;
                uint16_t* to = litSrc_ + (i * kRingSize + ((t + j) & (kRingSize - 1))) * kLitRow;
                for (int k = 0; k < kLitRow; k++) to[k] = from[k];
            }
        fence();  // entries before the new tail
        r.tail = t + cnt;
        sl.h = e;
        if (!(notesHeld_ >> i & 1)) {  // the steps that start in the window are new
            for (int32_t k = step32(s, true), end = step32(e, true); k < end; k++) notes_[i] &= ~(1u << (k & 31));
            notes_[i] |= starts;
        }
        return true;
    }
}

int Scheduler::takeLit(LitRecord* out, int cap) {
    if (!litRing_) return 0;
    const uint32_t t = litTail_;
    fence();  // records before the tail
    uint32_t h = litHead_;
    if (t - h > (uint32_t)kLitRing) h = t - kLitRing;  // overrun: the oldest are gone
    int n = 0;
    while (h != t && n < cap) out[n++] = litRing_[h++ & (kLitRing - 1)];
    // the interrupt may have overwritten what was read meanwhile: keep only
    // records it can't have reached (at most kLitRing behind its tail)
    const uint32_t t2 = litTail_;
    if (t2 - (h - (uint32_t)n) > (uint32_t)kLitRing) {
        const int lost = (int)(t2 - (h - (uint32_t)n) - kLitRing);
        if (lost >= n) n = 0;
        else {
            for (int k = 0; k + lost < n; k++) out[k] = out[k + lost];
            n -= lost;
        }
    }
    litHead_ = h;
    return n;
}

int Scheduler::update(uint32_t (*clockUs)(), uint32_t budgetUs) {
    if (idleValid_ && (int32_t)(block_ - idleUntil_) < 0) {
        stats_.idleUpdates++;
        return 0;
    }
    idleValid_ = false;
    retireAnchor();
    int64_t now = (int64_t)block_ * kBlockSamples;
    Q nowC = cycleAt(now);
    Q target = cycleAt(now + lookahead_);
    uint32_t t0 = clockUs ? clockUs() : 0;
    uint32_t waiting = 0;  // slots whose ring is full this round
    int queries = 0;
    for (;;) {
        if (clockUs && clockUs() - t0 >= budgetUs) break;
        int i = -1;
        for (int j = 0; j < kSlots; j++) {
            const Slot& s = slot_[j];
            if ((!s.expr && !s.pending) || (waiting >> j & 1) || !(s.h < target)) continue;
            if (i < 0 || s.h < slot_[i].h) i = j;
        }
        if (i < 0) {
            if (!waiting) setIdle();  // all queued: nothing to do for a while
            break;
        }
        Slot& s = slot_[i];
        // stalled (e.g. project load): skip what can no longer play in time
        if (sampleAt(s.h) + (int64_t)lateBlocks_ * kBlockSamples < now) {
            s.h = nowC;
            stats_.skips++;
        }
        if (s.pending && !(s.h < s.at)) {
            takeNext(s);
            if (s.h > s.at) truncate(i, sampleAt(s.at));  // after a skip
        }
        if (!s.expr) {  // silent until the switch (or for good)
            if (s.pending) s.h = s.at;
            continue;
        }
        Q w = window();
        Q e = gridAfter(s.h, w);
        if (s.pending && s.at < e) e = s.at;
        if (hasPrev_ && s.h < cur_.c0 && cur_.c0 < e) e = cur_.c0;
        const uint32_t q0 = clockUs ? clockUs() : 0;
        const bool queued = queryWindow(i, s.h, e);
        if (!queued) waiting |= 1u << i;
        if (clockUs) {
            const uint32_t us = clockUs() - q0;
            stats_.slotUs[i] += us;
            if (us > stats_.slotUsMax[i]) stats_.slotUsMax[i] = us;
        }
        if (queued) stats_.slotWindows[i]++;
        queries++;
    }
    return queries;
}

// ---- encoders (main loop) ------------------------------------------------------
#if defined(__arm__)  // (a few times a second: small, not fast)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif

uint32_t Scheduler::encoderSlots(uint32_t encoders) const {
    uint32_t m = 0;
    for (int i = 0; i < kSlots; i++) {
        const Slot& s = slot_[i];
        if ((encodersIn(*live_, s.expr) | (s.pending ? encodersIn(*live_, s.next) : 0)) & encoders) m |= 1u << i;
    }
    return m;
}

void Scheduler::encoderFreeze(int i) {
    for (Slot& s : slot_) {
        if (s.expr) encodersToNumbers(*live_, s.expr, 1u << i, false, true);
        if (s.pending && s.next) encodersToNumbers(*live_, s.next, 1u << i, false, true);
    }
}

bool Scheduler::encoderPlays(int i, EncoderUse& u) const {
    for (int k = 0; k < kSlots && !u.node; k++) u = findEncoder(*live_, plainRoot(k), i, k >= kSampleSlots);
    return u.node != 0;
}

bool Scheduler::requery(int i, uint32_t lead) {
    Slot& s = slot_[i];
    if (!s.expr && !s.pending) return false;
    Q at = cycleAt((int64_t)block_ * kBlockSamples + lead);
    if (at < s.trig) at = s.trig;
    if (!s.pending && at < s.at) at = s.at;
    if (at < s.h) {
        idleValid_ = false;
        truncate(i, sampleAt(at));
        s.h = at;
    }
    return true;
}

// The entries of the events slot i is in right now; none: of its last onset,
// up to a cycle back.
int Scheduler::eventsNow(int i, Entry* out, int cap) {
    const Slot& s = slot_[i];
    const Q now = nowCycle();
    const Arc look[] = {{now, now + Q{1, kNowGrid}}, {now - Q{1, 4}, now}, {now - Q{1, 1}, now}};
    const float spc = (float)anchorFor(now).num / (float)anchorFor(now).den;
    for (const Arc& a : look) {
        Error err;
        setQueryTrigger(s.trig);
        const int n = queryPattern(*live_, s.expr, a, buf_, bufCap_, err);
        setQueryTrigger(Q{0, 1});
        int k = 0;
        Q last{0, 1};
        for (int j = 0; j < n; j++) {
            const Event& e = buf_[j];
            const bool back = &a != look;
            if (back && (!e.hasWhole || !(e.whole.s == e.part.s))) continue;
            if (back && k && e.whole.s < last) continue;
            if (back && (!k || last < e.whole.s)) last = e.whole.s, k = 0;
            if (k == cap) continue;
            memset(&out[k], 0, sizeof out[k]);
            const Q len = e.hasWhole ? e.whole.e - e.whole.s : Q{1, 1};
            if (mapper_->map(*live_, i, e, spc, (float)len.n / (float)len.d * spc, out[k])) k++;
        }
        if (k) return k;
    }
    return 0;
}

bool Scheduler::sendControls(int i, const EncoderState* was) {
    if (i < kSampleSlots || !slot_[i].expr || !mapper_->tracker() || muted(i)) return true;
    if (nowHead_ != nowTail_) return false;
    Entry is[kNow], old[kNow];
    const int n = eventsNow(i, is, kNow);
    EncoderState keep[kEncoders];
    memcpy(keep, gEncoders, sizeof keep);
    memcpy(gEncoders, was, sizeof keep);
    const int m = n ? eventsNow(i, old, kNow) : 0;
    memcpy(gEncoders, keep, sizeof keep);
    uint32_t t = nowTail_;
    for (int j = 0; j < n; j++) {
        Entry& e = is[j];
        const Entry* o = m == n ? &old[j] : nullptr;
        int k = 0;
        bool any = false;
        for (int x = 0; x < e.nmods; x++) {
            const TMod id = (TMod)e.modId[x];
            bool take = id == TMod::Cc || id == TMod::Bend || id == TMod::Touch || id == TMod::ParamCc || id == TMod::ParamCcB;
            for (int y = 0; take && o && y < o->nmods; y++) take = o->modId[y] != e.modId[x] || o->modVal[y] != e.modVal[x];
            any = any || take;
            if (!take && id != TMod::ChanB) continue;
            e.modId[k] = e.modId[x];
            e.modVal[k++] = e.modVal[x];
        }
        if (!any) continue;
        e.nmods = (uint8_t)k;
        e.kind = EntryKind::Control;
        e.dur = 0;
        e.block = block_;
        e.offset = 0;
        now_[t % kNow].e = e;
        now_[t % kNow].slot = (uint8_t)i;
        t++;
    }
    fence();  // entries before the new tail
    nowTail_ = t;
    return true;
}

#if defined(__arm__)
#pragma GCC pop_options
#endif

// ---- interrupt ---------------------------------------------------------------

// Channels (bits) of slot i's Tie entries due by block `by` (interrupt).
uint16_t Scheduler::tieChannels(int i, uint32_t by) const {
    const Ring& r = ring_[i];
    uint32_t h = r.head;
    const uint32_t t = r.tail;
    if (h == t) return 0;
    fence();
    uint16_t m = 0;
    for (; h != t; h++) {
        const Entry& e = r.e[h & (kRingSize - 1)];
        if ((int32_t)(by - e.block) < 0) break;
        if (e.kind == EntryKind::Note && (e.voices & kEntryTie)) m |= (uint16_t)(1u << (e.chan & 15));
    }
    return m;
}

// MIDI slot i, after this block's note-ons: send the due note-offs the first
// pass held back, unless they may still wait (due this block, and a slide
// with no note-on on its channel yet, or a tie due next block).
void Scheduler::releaseHeld(Voice& v, int i, uint32_t b, uint16_t onChans, uint16_t ties) {
    if (!nOff_[i]) return;
    for (Off& o : off_[i]) {
        if (!o.active || (int32_t)(o.block - b) > 0) continue;
        const uint16_t bit = (uint16_t)(1u << (o.chan & 15));
        const bool wait = o.block == b && (o.slide ? !(onChans & bit) : (ties & bit) != 0);
        if (wait) continue;
        o.active = false;
        nOff_[i]--;
        v.noteOff(i, o.chan, o.note, o.offset, o.tag);
    }
}

// The steps entry h of slot i came from, for the editor (interrupt).
void Scheduler::recordLit(int i, uint32_t h, const Entry& e) {
    if (!litRing_) return;
    const uint16_t* src = litSrc_ + (i * kRingSize + (h & (kRingSize - 1))) * kLitRow;
    const uint16_t* fn = src + kLitSrc;
    if (!src[0] && !fn[0]) return;
    LitRecord& l = litRing_[litTail_ & (kLitRing - 1)];
    l.block = e.block;
    l.dur = e.dur;
    l.offset = e.offset;
    l.slot = (uint8_t)i;
    l.n = 0;
    for (int k = 0; k < kLitSrc && src[k]; k++) l.src[l.n++] = src[k];
    l.nfn = 0;
    for (int k = 0; k < kLitFn && fn[k]; k++) l.fn[l.nfn++] = fn[k];
    l.len = src[kLitRow - 1];
    fence();
    litTail_ = litTail_ + 1;
}

void Scheduler::quiet(Voice& v) {
    memset(off_, 0, sizeof off_);
    memset(nOff_, 0, sizeof nOff_);
    v.allOff();
}

void Scheduler::tick(Voice& v) {
    const uint32_t b = block_;
    if (hushReq_ != hushSeen_) {
        hushSeen_ = hushReq_;
        quiet(v);
    }
    for (; nowHead_ != nowTail_; nowHead_ = nowHead_ + 1) {  // sendControls
        fence();
        const NowEntry& n = now_[nowHead_ % kNow];
        v.noteOn(n.slot, n.e, 0);
    }
    // MIDI slots (docs/tidal_acid.md): a due note-off waits for this
    // block's note-ons when it slides into the next note (Slide) or a Tie on
    // its channel is due by the next block (the tie extends it); the second
    // pass below sends what is left after the note-ons, at most one block
    // late (a note's end and the next onset can round to different blocks).
    uint16_t ties[kSlots - kSampleSlots] = {0};
    for (int i = 0; i < kSlots; i++) {
        if (!nOff_[i]) continue;
        const bool midi = i >= kSampleSlots;
        if (midi) ties[i - kSampleSlots] = tieChannels(i, b + 1);
        for (Off& o : off_[i])
            if (o.active && (int32_t)(o.block - b) <= 0) {
                if (midi && (o.slide || (ties[i - kSampleSlots] >> (o.chan & 15) & 1))) continue;
                o.active = false;
                nOff_[i]--;
                v.noteOff(i, o.chan, o.note, o.offset, o.tag);
            }
    }
    int starts = 0;
    for (int k = 0; k < kSlots; k++) {
        const bool sample = k < kSampleSlots;
        const int i = sample ? (rr_ + k) % kSampleSlots : k;
        Ring& r = ring_[i];
        uint32_t h = r.head;
        const uint32_t t = r.tail;
        uint16_t onChans = 0;  // MIDI: channels that got a note-on this block
        if (h == t) {
            if (!sample) releaseHeld(v, i, b, onChans, ties[i - kSampleSlots]);
            continue;
        }
        fence();  // read the entries after seeing the tail
        while (h != t) {
            const Entry& e = r.e[h & (kRingSize - 1)];
            int32_t late = (int32_t)(b - e.block);
            if (late < 0) break;
            if ((uint32_t)late > lateBlocks_) {
                stats_.dropped++;
                h++;
                continue;
            }
            // a later start due now that keeps fewer than k others ringing
            // (its own `voices`, at most players_) would cut this one anyway:
            // the k-th start after it cuts it if k >= that start's voices
            if (sample && players_ > 0) {
                bool cut = false;
                for (int k = 1; h + k != t && k <= players_ && !cut; k++) {
                    const Entry& later = r.e[(h + k) & (kRingSize - 1)];
                    if ((int32_t)(b - later.block) < 0) break;
                    const int v = later.voices && later.voices < players_ ? later.voices : players_;
                    cut = k >= v;
                }
                if (cut) {
                    stats_.superseded++;
                    h++;
                    continue;
                }
            }
            if (muted_ & (1u << i)) {  // muted: consumed on time, not played
                stats_.muted++;
                v.mutedNote(i, e);
                recordLit(i, h, e);
                h++;
                continue;
            }
            if (sample && cap_ > 0 && starts >= cap_) {
                stats_.capped++;
                break;
            }
            Off* offs = off_[i];
            if (sample && players_ <= 1 && nOff_[i]) {  // one voice per sample slot: a new note cuts the old one
                for (int j = 0; j < kMaxPendingOffs; j++) offs[j].active = false;
                nOff_[i] = 0;
            }
            // MIDI: a tie, or a note of the pitch a slide is holding, extends
            // the held note instead of starting one; any other note of a
            // pitch still sounding on its channel releases it first (a clean
            // retrigger, not on-on-off-off)
            Off* held = nullptr;
            if (!sample && e.kind == EntryKind::Note && nOff_[i]) {
                for (int j = 0; j < kMaxPendingOffs; j++) {
                    Off& o = offs[j];
                    if (!o.active || o.chan != e.chan) continue;
                    if (e.voices & kEntryTie) {
                        if (!held || (int32_t)(o.block - held->block) > 0) held = &o;
                    } else if (o.note == e.note) {
                        if (o.slide) {
                            held = &o;
                        } else {
                            o.active = false;
                            nOff_[i]--;
                            v.noteOff(i, o.chan, o.note, 0, o.tag);
                        }
                    }
                }
            }
            if (held) {
                const uint64_t at = (uint64_t)e.block * kBlockSamples + e.offset + e.dur;
                held->block = (uint32_t)(at / kBlockSamples);
                held->offset = (uint8_t)(at % kBlockSamples);
                held->slide = (e.voices & kEntrySlide) != 0;
                stats_.tied++;
                recordLit(i, h, e);
                h++;
                continue;
            }
            const uint16_t tag = v.noteOn(i, e, (uint32_t)late);
            if (sample) starts++;
            else onChans |= (uint16_t)(1u << (e.chan & 15));
            recordLit(i, h, e);
            if (e.dur) {
                uint64_t at = (uint64_t)e.block * kBlockSamples + e.offset + e.dur;
                Off* slotFor = nullptr;
                for (int j = 0; j < kMaxPendingOffs && !slotFor; j++)
                    if (!offs[j].active) slotFor = &offs[j];
                if (!slotFor) {  // full: release the oldest now
                    slotFor = &offs[0];
                    for (int j = 1; j < kMaxPendingOffs; j++)
                        if ((int32_t)(offs[j].block - slotFor->block) < 0) slotFor = &offs[j];
                    v.noteOff(i, slotFor->chan, slotFor->note, 0, slotFor->tag);
                } else {
                    nOff_[i]++;
                }
                slotFor->block = (uint32_t)(at / kBlockSamples);
                slotFor->offset = (uint8_t)(at % kBlockSamples);
                slotFor->note = e.note;
                slotFor->chan = e.chan;
                slotFor->tag = tag;
                slotFor->slide = !sample && (e.voices & kEntrySlide);
                slotFor->active = true;
            }
            h++;
        }
        fence();  // done with the entries before publishing the head
        r.head = h;
        if (!sample) releaseHeld(v, i, b, onChans, ties[i - kSampleSlots]);
    }
    rr_ = (uint8_t)((rr_ + 1) % kSampleSlots);
    block_ = b + 1;
}

}  // namespace tc
