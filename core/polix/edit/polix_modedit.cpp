#include "polix_modedit.h"

#include <stdio.h>

namespace polix
{

namespace
{

int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

int roundDiv(float x)
{
    return static_cast<int>(x >= 0.0f ? x + 0.5f : x - 0.5f);
}

enum class Unit : uint8_t
{
    Volts,    // 0.1 V steps
    Semis,    // 1/12 V
    Octaves,  // 1 V
    Steps,    // Scale (User): 1 V
    Param,    // one step of a continuous destination: 5 V / (max - min)
};

Unit unitOf(Dest d)
{
    switch (d)
    {
        case Dest::PitchPre:
        case Dest::PitchPost:
        case Dest::PitchOffset:
        case Dest::Root: return Unit::Semis;
        case Dest::Octave: return Unit::Octaves;
        case Dest::ScaleUser: return Unit::Steps;
        default: return destInfo(d).kind == DestKind::Continuous ? Unit::Param : Unit::Volts;
    }
}

float unitMv(Dest d)
{
    switch (unitOf(d))
    {
        case Unit::Semis: return 1000.0f / 12.0f;
        case Unit::Octaves:
        case Unit::Steps: return 1000.0f;
        case Unit::Param:
        {
            const DestInfo& i = destInfo(d);
            return 5000.0f / static_cast<float>(i.max - i.min > 0 ? i.max - i.min : 1);
        }
        default: return 100.0f;
    }
}

int coarseUnits(Dest d)
{
    switch (unitOf(d))
    {
        case Unit::Semis: return 12;
        case Unit::Volts: return 10;
        case Unit::Param:
        {
            const DestInfo& i = destInfo(d);
            return i.max - i.min >= 20 ? 10 : 1;
        }
        default: return 1;
    }
}

bool valid(int lane, int stage)
{
    return lane >= 0 && lane < kModLanes && stage >= 0 && stage < kStages;
}

} // namespace

bool modLaneIsGate(const ModLaneData& lane)
{
    const DestKind k = destInfo(lane.dest).kind;
    return k == DestKind::Gate || k == DestKind::Trigger || lane.cvType == CvType::GateToggle;
}

void stepModStage(Preset& p, int lane, int stage, int delta, bool coarse)
{
    if (!valid(lane, stage) || delta == 0)
        return;
    ModLaneData& l = p.lane[lane];
    const uint8_t bit = static_cast<uint8_t>(1u << stage);
    if (modLaneIsGate(l))
    {
        l.gateMask = delta > 0 ? (l.gateMask | bit) : (l.gateMask & ~bit);
        return;
    }
    const float unit = unitMv(l.dest);
    const int units = roundDiv(l.millivolts[stage] / unit) + delta * (coarse ? coarseUnits(l.dest) : 1);
    const int lo = l.cvType == CvType::Unipolar ? 0 : -5000;
    l.millivolts[stage] = static_cast<int16_t>(clampi(roundDiv(units * unit), lo, 5000));
}

void tapModStage(Preset& p, int lane, int stage)
{
    if (!valid(lane, stage) || !modLaneIsGate(p.lane[lane]))
        return;
    p.lane[lane].gateMask ^= static_cast<uint8_t>(1u << stage);
}

void toggleModRamp(Preset& p, int lane, int stage)
{
    if (!valid(lane, stage) || modLaneIsGate(p.lane[lane]))
        return;
    p.lane[lane].rampMask ^= static_cast<uint8_t>(1u << stage);
}

void clearModStage(Preset& p, int lane, int stage)
{
    if (!valid(lane, stage))
        return;
    ModLaneData& l = p.lane[lane];
    const uint8_t bit = static_cast<uint8_t>(1u << stage);
    l.millivolts[stage] = 0;
    l.gateMask &= static_cast<uint8_t>(~bit);
    l.rampMask &= static_cast<uint8_t>(~bit);
}

void modStageText(const Preset& p, int lane, int stage, char* out, int cap)
{
    if (cap <= 0)
        return;
    const size_t n = static_cast<size_t>(cap);
    out[0] = 0;
    if (!valid(lane, stage))
        return;
    const ModLaneData& l = p.lane[lane];
    if (modLaneIsGate(l))
    {
        snprintf(out, n, "%s", (l.gateMask >> stage) & 1u ? "On" : "--");
        return;
    }
    const int mv = l.millivolts[stage];
    const int units = roundDiv(mv / unitMv(l.dest));
    switch (unitOf(l.dest))
    {
        case Unit::Semis: snprintf(out, n, "%+dst", units); break;
        case Unit::Octaves: snprintf(out, n, "%+doct", units); break;
        case Unit::Steps:
        case Unit::Param: snprintf(out, n, "%+d", units); break;
        default:
        {
            const int tenths = roundDiv(mv / 100.0f);
            const int a = tenths < 0 ? -tenths : tenths;
            snprintf(out, n, "%c%d.%dV", tenths < 0 ? '-' : '+', a / 10, a % 10);
            break;
        }
    }
}

int modStageLevel(const Preset& p, int lane, int stage)
{
    if (!valid(lane, stage))
        return 0;
    const ModLaneData& l = p.lane[lane];
    if (modLaneIsGate(l))
        return (l.gateMask >> stage) & 1u ? 3 : 0;
    const int mv = l.millivolts[stage] < 0 ? -l.millivolts[stage] : l.millivolts[stage];
    if (mv == 0)
        return 0;
    return mv < 1700 ? 1 : (mv < 3400 ? 2 : 3);
}

const char* assignName(uint8_t assign)
{
    switch (assign & 3u)
    {
        case 1: return "TRK 1";
        case 2: return "TRK 2";
        case 3: return "TRK 1+2";
        default: return "--";
    }
}

} // namespace polix
