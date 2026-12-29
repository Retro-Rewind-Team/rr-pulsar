#ifndef _CUSTOMCHARACTERS_
#define _CUSTOMCHARACTERS_

#include <kamek.hpp>
#include <MarioKartWii/System/Identifiers.hpp>
#include <core/egg/mem/ExpHeap.hpp>

namespace Pulsar {
namespace Driver {

enum {
    CHARACTER_COUNT = 0x18,
    MAX_CUSTOM_CHARACTER_SLOTS = 100,
    SHINY_SLOT_FLAG = 0x80
};

enum DriverLoadState {
    DRIVER_LOAD_IDLE,
    DRIVER_LOAD_RUNNING,
    DRIVER_LOAD_READY
};

struct DriverLoad {
    volatile u8 state;
    u8 character;
    u8 slot;
    bool hasRequest;
    u8 requestCharacter;
    u8 requestSlot;
    bool refreshIcon;
    u8 iconCharacter;
    void *data;
    EGG::ExpHeap *heap;
    char path[0x80];
};

extern bool characterTables[CHARACTER_COUNT][MAX_CUSTOM_CHARACTER_SLOTS + 1];
extern u8 selectedSlots[4][CHARACTER_COUNT];

void CreateCharacterTable();
bool LoadDriverBRRES(u8 player, CharacterId character, u32 slot);

}  // namespace Driver
}  // namespace Pulsar

#endif
