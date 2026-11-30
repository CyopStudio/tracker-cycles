#include "polix_scaleedit.h"

#include "../engine/polix_engine.h"
#include "../engine/polix_scale.h"

namespace polix
{

bool scaleIsUser(const Preset& p)
{
    return p.scaleIndex >= kFactoryScales && p.scaleIndex < kTotalScales;
}

int userScaleIndex(const Preset& p)
{
    return scaleIsUser(p) ? p.scaleIndex - kFactoryScales : -1;
}

uint16_t scaleAbsoluteMask(const Preset& p, const GlobalSettings& g)
{
    return absoluteMask(resolveScale(p, g, 0, 0, nullptr));
}

int scaleRoot(const Preset& p, const GlobalSettings& g)
{
    return resolveScale(p, g, 0, 0, nullptr).root;
}

bool toggleScaleNote(Preset& p, GlobalSettings& g, int pc)
{
    const int u = userScaleIndex(p);
    if (u < 0 || pc < 0 || pc > 11)
        return false;
    UserScale& s = g.userScale[u];
    const int rel = (pc - s.root % 12 + 12) % 12;
    const uint16_t mask = static_cast<uint16_t>((s.mask ^ (1u << rel)) & 0x0FFFu);
    if (mask == 0)
        return false;
    s.mask = mask;
    return true;
}

void copyScaleToUser(Preset& p, GlobalSettings& g, int dst)
{
    if (dst < 0 || dst >= kUserScales)
        return;
    const ScaleRef s = resolveScale(p, g, 0, 0, nullptr);
    g.userScale[dst].mask = s.mask ? s.mask : 0x0FFF;
    g.userScale[dst].root = s.root;
    p.scaleIndex = static_cast<uint8_t>(kFactoryScales + dst);
}

} // namespace polix
