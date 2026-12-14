#ifndef _PULSAR_RR_CHARACTER_
#define _PULSAR_RR_CHARACTER_

#include <kamek.hpp>
#include <Driver/CustomCharacters.hpp>

namespace Pulsar {
class IO;

namespace RRCharacter {

const u32 magic = 0x52524348;  // RRCH
const u16 version = 1;

struct File {
    u32 magic;
    u16 version;
    u16 padding;
    u8 holoUnlocks[Driver::CHARACTER_COUNT][(Driver::MAX_CUSTOM_CHARACTER_SLOTS + 8) / 8];
};

void Init(IO &io);
bool IsHoloUnlocked(u32 character, u32 slot);
void UnlockHolo(u32 character, u32 slot);

}  // namespace RRCharacter
}  // namespace Pulsar

#endif
