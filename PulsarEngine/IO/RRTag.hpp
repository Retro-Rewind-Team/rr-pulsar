#ifndef _PULSAR_RRTAG_
#define _PULSAR_RRTAG_

#include <Driver/CustomCharacters.hpp>

namespace Pulsar {
class IO;
namespace RRTag {

const u32 magic = 'RRTG';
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
    MiiOutfitCState miiOutfitC;
};
static_assert(sizeof(Profile) % 32 == 0, "RRTag record alignment");

const u32 offlineId = 0x80;
const u32 onlineId = 0x81;

struct RaceCount {
    u32 crc32;
    u32 id;
    u32 races;
    u32 wins;
    u32 padding[4];
};

struct Header {
    u32 magic;
    u32 version;
    u32 recordSize;
    u32 padding[5];
};

void Init(IO &io);
Profile *Load(u32 pid);
bool Save();
const RaceCount *RecordRace(u32 pid, u32 crc32, u32 id, bool win);

}  // namespace RRTag
}  // namespace Pulsar

#endif
