// Tracker Cycles. Copyright (C) 2026 CyopStudio and Tracker Cycles contributors.
// GPL-3.0-or-later, with an additional permission for Polyend Tracker CE (tidal/LICENSE).
// Perform mode, Launch (docs/tidal_launch.md): the blocks of every page as
// pads, tracks across and pages down. A pad queues its block for the next 1,
// 2, 4 or 8 bars: the player gets it at once as `jumpMod`, so the switch is on
// time whatever the main loop does; the editor follows when it has happened.
#include "../core/sample_pool.h"
#include "cold.h"
#include "editor_impl.h"

TC_COLD_BEGIN
namespace tc {

// The page (and the block's place on it) that slot s plays; page -1: nothing
Editor::Clip Editor::playingClip(int s) const {
    if (!playing_[s]) return {playPage_[s], playIdx_[s]};
    return {(int8_t)page_, (uint8_t)prog_->blockIndex(playing_[s])};
}

// What slot s plays is a block of the page shown (loaded again: new node ids)
void Editor::linkPlaying(int s) {
    state_[s] = SlotState::Playing;  // here or on another page: the slot plays
    if (playPage_[s] != page_) return;
    const uint16_t b = playIdx_[s] < prog_->blockCount() ? prog_->blockAt(playIdx_[s]) : 0;
    if (!b || prog_->blockSlot(b) != s) return;
    prog_->block[s] = b;
    playing_[s] = b;
    playPage_[s] = -1;
    if (out_) out_->relink(*prog_, s);
}

// The table of all pages' blocks. A page has as many rows as the track with
// the most blocks on it (at least one).
bool Editor::launchScan() {
    Program* sp = out_ && out_->pageFiles() ? out_->spareProgram() : nullptr;
    if (!sp) return error("Launch needs the project's files"), false;
    abortEdit();
    dropEmptyBlocks();
    Label m;
    if (!writePages(m)) return error(m), false;
    launchRows_ = 0;
    for (int page = 0; page < pages_; page++) {
        const int base = launchRows_;
        const bool read = readSpare(*sp, page);
        uint8_t count[kSlots] = {};
        for (int i = -1; i < (read ? sp->blockCount() : 0); i++) {
            const uint16_t b = i < 0 ? 0 : sp->blockAt(i);
            const int s = b ? sp->blockSlot(b) : 0;
            const int row = base + (b ? count[s] : 0);
            if (row >= kLaunchRows || (b && (s >= kSlots || !sp->at(b).first))) continue;
            LaunchRow& r = launchRow_[row];
            if (row == launchRows_) {
                launchRows_++;
                memset(&r, 0, sizeof r);
                r.page = (int8_t)page;
                r.version = (uint8_t)(row - base);
            }
            if (!b) continue;
            count[s]++;
            r.block[s] = (uint8_t)(i + 1);
            char* name = r.name[s];  // its first sound, else how the code starts
            forEachSound(*sp, b, [](void* to, const Program& p, uint16_t n) {
                if (!*(char*)to) snprintf((char*)to, sizeof r.name[0], "%s", p.str((int)p.at(n).a));
            }, name);
            if (*name) continue;
            char code[64];
            code[0] = 0;
            Renderer rd(code, sizeof code);
            rd.expr(*sp, sp->at(b).first);
            snprintf(name, sizeof r.name[0], "%.8s", code);
        }
        out_->betweenPages();
    }
    launchScroll(0);
    return true;
}

void Editor::launchScroll(int n) {
    launchTop_ = std::max(0, std::min(launchTop_ + n, launchRows_ - kPerfRows));
    perfShown_++;
}

// What a pad shows; `name` in its cell
LaunchCell Editor::launchCell(int pad, Str<24>& name) const {
    const int col = pad % kPerfCols, row = pad / kPerfCols;
    name.clear();
    if (col > kSampleSlots) {
        const int i = row * 3 + col - kSampleSlots - 1;
        name.printf("snap %d", i + 1);
        return i == snapNext_ ? LaunchCell::Queued : i == snapOn_ ? LaunchCell::Playing
             : launchSnap_[i].used ? LaunchCell::Ready : LaunchCell::Off;
    }
    if (launchTop_ + row >= launchRows_) return LaunchCell::None;
    const LaunchRow& r = launchRow_[launchTop_ + row];
    int has = 0, plays = 0;
    int soon = 0;
    const int first = launchMidi_ ? kSampleSlots : 0;
    for (int s = 0; s < kSlots; s++) {
        if (!r.block[s] || (col < kSampleSlots && s != first + col)) continue;
        const Clip want{r.page, (uint8_t)(r.block[s] - 1)};
        has++;
        if (launchWant_[s].page != kClipKeep) soon += launchWant_[s] == want;
        else if (launchAt_[s]) soon += launchNext_[s] == want;
        else plays += playingClip(s) == want;
        name = r.name[s];
    }
    if (col == kSampleSlots) {
        name = pageNames_[r.page];
        if (r.version) name.printf("%.7s %d", pageNames_[r.page], r.version + 1);
    }
    if (!has) return LaunchCell::None;
    if (soon && soon + plays == has) return LaunchCell::Queued;
    if (plays == has) return LaunchCell::Playing;
    return col < kSampleSlots && !launchMidi_ && soundState(name.c_str()) == EditorOutput::Sound::Loading ? LaunchCell::Loading
                                                                                                      : LaunchCell::Ready;
}

uint32_t Editor::launchPages() const {
    uint32_t pages = 0;
    for (int r = launchTop_; launchOpen() && r < launchRows_ && r < launchTop_ + kPerfRows; r++) pages |= 1u << launchRow_[r].page;
    return pages;
}

int Editor::launchWait(int& queued) const {  // bars to the next switch
    int bars = 0;
    queued = 0;
    for (int s = 0; s < kSlots; s++) {
        if (!launchAt_[s]) continue;
        const int n = launchAt_[s] - launchCycle_;
        if (!queued++ || n < bars) bars = n;
    }
    return bars;
}

// The sounds of what `c` names, as launchWanted(); true if some aren't loaded
bool Editor::launchNeeds(const Clip* c) {
    struct Names {
        Editor* ed;
        bool wait, full;
    } v{this, false, false};
    Program* sp = out_->spareProgram();
    launchNames_ = 0;
    for (int page = 0; page < pages_; page++) {
        bool read = false;
        for (int s = 0; s < kSampleSlots; s++) {
            if (c[s].page != page || (!read && !(read = readSpare(*sp, page)))) continue;
            if (c[s].idx >= sp->blockCount()) continue;
            forEachSound(*sp, sp->blockAt(c[s].idx), [](void* ctx, const Program& p, uint16_t n) {
                Names& v = *static_cast<Names*>(ctx);
                Editor& e = *v.ed;
                const char* name = p.str((int)p.at(n).a);
                for (int i = 0; i < e.launchNames_; i++)
                    if (!strcmp(e.launchName_[i], name)) return;
                const EditorOutput::Sound st = e.soundState(name);
                if (st == EditorOutput::Sound::Missing) return;
                v.wait |= st != EditorOutput::Sound::Ready;
                if (e.launchNames_ == kLaunchNames) v.full = true;
                else snprintf(e.launchName_[e.launchNames_++], sizeof e.launchName_[0], "%s", name);
            }, &v);
        }
        if (read) out_->betweenPages();
    }
    return v.wait && !v.full;
}

void Editor::launchForget() {
    for (Clip& c : launchWant_) c = {kClipKeep, 0};
    launchNames_ = 0;
    launchWantSnap_ = -1;
}

// A pad: queued at once, or as soon as its sounds are loaded (what plays goes on)
void Editor::launch(const Clip* c, int snap) {
    Clip all[kSlots];
    bool others = false;
    for (int s = 0; s < kSlots; s++) {
        const bool mine = c[s].page != kClipKeep;
        all[s] = mine ? c[s] : launchWant_[s];
        if (mine) launchWant_[s] = {kClipKeep, 0};  // pressed again: the last one counts
        others |= launchWant_[s].page != kClipKeep;
    }
    if (launchNeeds(c)) {
        memcpy(launchWant_, all, sizeof all);
        if (others) launchNeeds(all);
        launchWantWhen_ = launchWhen_;
        if (snap >= 0 || !others) launchWantSnap_ = (int8_t)snap;
        out_->soundsWanted();
        perfShown_++;
        return info("loading its sounds, then it starts");
    }
    if (others) launchNeeds(launchWant_);  // still waiting
    else launchForget();
    if (launchQueue(c, launchWhen_) && snap >= 0) snapNext_ = (int8_t)snap;
}

// Queue what `c` names for every slot (page kClipKeep: leave it, kClipStop: silence)
bool Editor::launchQueue(const Clip* c, int when) {
    Program* sp = out_->spareProgram();
    const int bars = launchBars(when);
    int32_t cycle = 0;
    float part, cps;
    if (out_->clock(cycle, part, cps)) launchCycle_ = cycle;
    const int32_t at = (cycle / bars + 1) * bars;
    Label bad;
    int n = 0, last = 0;
    for (int page = kClipStop; page < pages_; page++) {
        bool read = false;
        for (int s = 0; s < kSlots; s++) {
            if (page == kClipKeep || c[s].page != page) continue;
            Error e;
            if (page < 0) {
                Label t = slotName(s);
                t += " $ silence";
                read = parseFile(*sp, t.c_str(), t.size(), e);
            } else if (!read) {
                read = readSpare(*sp, page);
            }
            const uint16_t b = read && c[s].idx < sp->blockCount() ? sp->blockAt(c[s].idx) : 0;
            Label err = "an error on its page";
            if (b) {
                setBlockLaunch(sp->at(b), Launch::JumpMod, (uint32_t)bars);
                sp->block[s] = b;
            }
            const bool ok = b && checkBlock(*sp, s, e) && (!trackerMode_ || trackerCheck(*sp, s, e));
            if (b && !ok) err = e.msg;
            if (!ok || !out_->evaluate(*sp, s, err)) {
                bad.printf("%s: %s", slotName(s).c_str(), err.c_str());
                continue;
            }
            launchAt_[s] = at;
            launchNext_[s] = c[s];
            n++;
            last = s;
            out_->betweenPages();
        }
    }
    perfShown_++;
    if (!bad.empty()) return error(bad), false;
    snapAt_ = at;
    const int wait = (int)(at - cycle);
    if (n) info(bad.printf(wait == 1 ? "%s%s: next bar" : "%s%s: in %d bars", slotName(last).c_str(), n > 1 ? " and others" : "", wait));
    return true;
}

// Slot s has switched to what was queued for it
void Editor::launchDone(int s) {
    const Clip c = launchNext_[s], want = launchWant_[s];
    forgetPlaying(s);
    launchWant_[s] = want;
    out_->requeue(1u << s, EditorOutput::Requeue::Done);
    if (c.page < 0) {
        out_->silence(s);
        state_[s] = prog_->block[s] ? SlotState::Edited : SlotState::Empty;
        return;
    }
    playPage_[s] = c.page;
    playIdx_[s] = c.idx;
    linkPlaying(s);
}

// Called with every poll, also while the screen isn't shown
void Editor::launchPoll(bool clock, int32_t cycle) {
    if (clock && cycle < launchCycle_) {  // started again from outside: what waited has happened
        for (int s = 0; s < kSlots; s++)
            if (launchAt_[s]) launchAt_[s] = -1;
        snapAt_ = perfFrom_ = 0;
        if (perfDrop_) perfDrop_ = cycle + 1;
    }
    if (cycle != launchCycle_) launchCycle_ = cycle, perfShown_++;
    if (launchNames_) {  // (one that turned out not to fit doesn't hold up the others)
        bool loading = false;
        for (int i = 0; i < launchNames_ && !loading; i++) loading = soundState(launchName_[i]) == EditorOutput::Sound::Loading;
        if (!loading) {
            // (they stay wanted until the player has them: nothing unloads them in between)
            if (launchQueue(launchWant_, launchWantWhen_) && launchWantSnap_ >= 0) snapNext_ = launchWantSnap_;
            launchForget();
        }
    }
    bool waits = false;
    for (int s = 0; s < kSlots; s++) {
        if (!launchAt_[s]) continue;
        if (clock && cycle < launchAt_[s]) waits = true;
        else launchDone(s);
    }
    if (snapNext_ < 0 || waits) return;  // the snapshot's mutes and moves
    const LaunchSnap& n = launchSnap_[snapNext_];
    if (clock && cycle < snapAt_) return;
    snapOn_ = snapNext_;
    snapNext_ = -1;
    for (int s = 0; s < kSlots; s++) setMuted(s, n.muted >> s & 1);
    perfOff(false);
    memcpy(perfOn_, n.on, sizeof perfOn_);
    perfIn_ = n.in;
    perfFrom_ = 0;
    perfChanged();
    perfSync();
}

void Editor::launchSnapKey(int i) {
    LaunchSnap& n = launchSnap_[i];
    Label m;
    if (launchSave_) {
        launchSave_ = false;
        n.used = true;
        n.muted = 0;
        n.in = (uint16_t)perfIn_;
        memcpy(n.on, perfOn_, sizeof n.on);
        for (int s = 0; s < kSlots; s++) {
            n.clip[s] = playingClip(s);
            n.muted |= (uint16_t)(muted_[s] << s);
        }
        snapOn_ = (int8_t)i;
        return info(m.printf("snapshot %d saved", i + 1));
    }
    if (!n.used) return info("empty: Copy, then this pad, saves what plays");
    Clip c[kSlots];
    for (int s = 0; s < kSlots; s++) {
        const Clip now = playingClip(s);
        c[s] = n.clip[s];
        if (c[s] == now || (c[s].page < 0 && now.page < 0)) c[s].page = kClipKeep;
        else if (c[s].page < 0) c[s] = {kClipStop, 0};
    }
    launchRequeue(EditorOutput::Requeue::Cancel);
    launch(c, i);
}

// What is queued happens now, or not at all (where it isn't too late for that)
void Editor::launchRequeue(EditorOutput::Requeue how) {
    const bool now = how == EditorOutput::Requeue::Now;
    uint32_t mask = 0;
    for (int s = 0; s < kSlots; s++) mask |= (uint32_t)(launchAt_[s] != 0) << s;
    if (mask) mask = out_->requeue(mask, how);
    for (int s = 0; s < kSlots; s++) {
        if (!(mask >> s & 1)) continue;
        if (now) launchDone(s);
        else launchAt_[s] = 0;
    }
    if (now && launchNames_) info("still loading its sounds");
    if (now) snapAt_ = 0;
    else snapNext_ = -1, launchForget();
}

void Editor::launchPad(int pad, bool shift) {
    const int col = pad % kPerfCols, row = launchTop_ + pad / kPerfCols;
    if (col > kSampleSlots) return launchSnapKey(pad / kPerfCols * 3 + col - kSampleSlots - 1);
    launchSave_ = false;
    if (row >= launchRows_) return;
    const LaunchRow& r = launchRow_[row];
    const int one = col < kSampleSlots ? col + (launchMidi_ ? kSampleSlots : 0) : -1;
    Clip c[kSlots];
    bool any = false;
    for (int s = 0; s < kSlots; s++) {
        c[s] = {kClipKeep, 0};
        if (one >= 0 && s != one) continue;
        const bool plays = slotPlays(s) || launchAt_[s];
        // the page's first row is the page: a track it doesn't have stops (Config can say no)
        if (shift ? plays : !r.block[s] && one < 0 && !r.version && plays && !perfKeys_[9]) c[s].page = kClipStop;
        else if (!shift && r.block[s]) c[s] = {r.page, (uint8_t)(r.block[s] - 1)};
        any |= c[s].page != kClipKeep;
    }
    if (any) launch(c);
}

void Editor::launchKey(int key, bool shift) {
    if (key < kPerfTrack0) return launchPad(key, shift);
    if (key >= kPerfWhen0 && key < kPerfDrop) {
        launchWhen_ = (uint8_t)(key - kPerfWhen0);
        return;
    }
    switch (key) {
        case kPerfMore: return launchScroll(shift ? kPerfRows : 1);
        case kPerfLess: return launchScroll(shift ? -kPerfRows : -1);
        case kPerfMute: launchMidi_ = !launchMidi_; return;
        case kPerfKeep:
            launchSave_ = !launchSave_;
            return info(launchSave_ ? "a pad on the right saves what plays, the mutes and the moves" : "not saved");
        case kPerfClear: return launchRequeue(EditorOutput::Requeue::Cancel);
        case kPerfDrop: return launchRequeue(EditorOutput::Requeue::Now);
        default: return;
    }
}

}  // namespace tc
TC_COLD_END
