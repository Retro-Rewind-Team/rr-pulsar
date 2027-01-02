#ifndef _PUL_WORLDWIDE_
#define _PUL_WORLDWIDE_
#include <types.hpp>
#include <IO/RRComp.hpp>

namespace Pulsar {
namespace WW {
const u8 noRegion = 0xff;
const u32 firstLaunch = 4;
struct Slot {
    const char *layout;
    const char *variant;
};
struct Group {
    u32 label, first, count, slotCount;
    u32 slots[3];
};
struct Mode {
    u8 region, chance100, chance150;
    bool battle, vanilla, useBR;
    CompRating::Mode cr;
    u32 label, description, search, playing, launch, color;
    const char *countKey;
    u32 flags, flags2, items, characters;
    u16 vehicles[3];
    bool penalty;
    u32 gap, ceiling;
    float gain;

    bool IsCompetitive() const {
        return cr != CompRating::MODE_COUNT;
    }
};
extern const u8 defaultRegion, compDefaultRegion;
extern const char countUrl[], compCountUrl[];
extern const float bonusFactor;
extern const u32 vrLabel, brLabel, crLabel;
extern const u32 groupSlotCount, publicGroupCount, modeCount;
extern const Slot groupSlots[], modeSlots[];
extern const u32 modeSlotCount;
extern const Group groups[];
extern const Mode modes[];
const Mode *Find(u32 region);
const Mode *Launch(u32 row);
u32 LaunchCount();
bool UsesBR(bool battle);
u8 BonusRegion(u32 week, u32 day);
}  // namespace WW
}  // namespace Pulsar
#endif
