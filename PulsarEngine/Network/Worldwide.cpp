#include <PulsarSystem.hpp>
#include <GlobalFunction.hpp>
#include <Network/Worldwide.hpp>

namespace Pulsar {
namespace WW {
#include <Worldwide.inc>

const Mode *Find(u32 region) {
    for (u32 i = 0; i < modeCount; ++i)
        if (modes[i].region == region)
            return &modes[i];
    return nullptr;
}

bool UsesBR(bool battle) {
    if (IsRegionalRoom()) {
        const Mode *mode = Find(System::sInstance->netMgr.region);
        if (mode)
            return mode->useBR;
    }
    return battle;
}

const Mode *Launch(u32 row) {
    if (row < firstLaunch)
        return nullptr;
    for (u32 i = 0; i < modeCount; ++i)
        if (modes[i].launch && row-- == firstLaunch)
            return &modes[i];
    return nullptr;
}

u32 LaunchCount() {
    u32 count = 0;
    for (u32 i = 0; i < modeCount; ++i)
        if (modes[i].launch)
            ++count;
    return count;
}

u8 BonusRegion(u32 week, u32 day) {
    if (!rotationCount || !(bonusDays & (1u << day)) || week % periodWeeks != weekOffset)
        return noRegion;
    return rotation[(week / periodWeeks) % rotationCount];
}
}  // namespace WW
}  // namespace Pulsar
