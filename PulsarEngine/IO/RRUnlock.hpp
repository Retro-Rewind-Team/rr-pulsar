#ifndef _PULSAR_RR_UNLOCK_
#define _PULSAR_RR_UNLOCK_

#include <Driver/CustomCharacters.hpp>
#include <core/rvl/OS/OSMutex.hpp>

namespace Pulsar {
class IO;
namespace RRUnlock {

const u32 magic = 'RRUL';
const u32 version = 1;
const u32 capacity = 511;

enum MiiOutfitCState {
    MII_C_LOCKED,
    MII_C_PENDING,
    MII_C_ACKNOWLEDGED
};

struct Profile {
    u32 pid;
    u32 selected;
    u32 races;
    u32 wins;
    u32 podiums;
    u32 customRaces;
    u32 characterRaces[Driver::CHARACTER_COUNT + 1];
    u32 characterWins[Driver::CHARACTER_COUNT + 1];
    u32 slotRaces[Driver::CHARACTER_COUNT][Driver::MAX_CUSTOM_CHARACTER_SLOTS];
    u32 unlocked[capacity];
    u16 bestVRRank;
    u16 miiOutfitC;
};
static_assert(sizeof(Profile) % 32 == 0, "RRUnlock record alignment");

const u32 offlineId = 0x80;
const u32 onlineId = 0x81;
const u32 firstModeId = 0x82;

struct RaceCount {
    u32 crc32;
    u32 id;
    u32 races;
    u32 wins;
    u32 padding[4];
};

struct ShinyUnlocks {
    u8 slots[Driver::CHARACTER_COUNT][(Driver::MAX_CUSTOM_CHARACTER_SLOTS + 8) / 8];
    u8 padding[8];
};
static_assert(sizeof(ShinyUnlocks) % 32 == 0, "Shiny unlock alignment");

struct Header {
    u32 magic;
    u32 version;
    u32 recordSize;
    u32 padding[5];
    ShinyUnlocks shiny[2];
};

extern OS::Mutex mutex;

void Init(IO &io);
bool IsShinyUnlocked(u32 character, u32 slot);
bool TryRollShiny(u32 character, u32 slot);
void FinishShinyRace(u32 character, u32 slot);
void UnlockShiny(u32 character, u32 slot);
Profile *Load(u32 pid);
bool Save();
const RaceCount *RecordRace(u32 pid, u32 crc32, u32 id, bool win);

}  // namespace RRUnlock
}  // namespace Pulsar

#endif
