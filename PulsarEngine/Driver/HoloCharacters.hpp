#ifndef _HOLOCHARACTERS_
#define _HOLOCHARACTERS_

#include <Driver/CustomCharacters.hpp>
#include <core/egg/mem/Heap.hpp>
#include <core/rvl/tpl.hpp>

namespace Pulsar {
namespace Driver {

enum {
    HOLO_ODDS = 2048,
    HOLO_COLOR_CACHE_SIZE = 0x400,
    HOLO_NAME_COLOR = 0x11
};

enum HoloGold {
    HOLO_GOLD_AUTO,
    HOLO_GOLD_OFF,
    HOLO_GOLD_ON
};

const float HOLO_HUE_SHIFTS[] = {60.0f, 90.0f, 120.0f, 150.0f, 180.0f, 210.0f, 240.0f, 270.0f, 300.0f};
const u32 HOLO_HUE_SHIFT_COUNT = sizeof(HOLO_HUE_SHIFTS) / sizeof(HOLO_HUE_SHIFTS[0]);
const u32 HOLO_FILE_MAGIC = 0x53484E59;  // SHNY

struct HoloFile {
    u32 magic;
    u8 roll;
    u8 gold;
    u8 padding[2];
};

struct HoloSkin {
    u8 shift;
    u8 gold;
};

struct HoloColors {
    u32 cache[HOLO_COLOR_CACHE_SIZE];
    float angle;
    float gold;
};

bool ChooseHoloColors(u32 character, u32 slot, const void *menuModel, EGG::Heap *heap);
void RecolorHoloModel(void *brres, u32 character, u32 slot, EGG::Heap *loaderHeap = nullptr);
void RecolorHoloIcon(TPLPalette *icon, u32 size, u32 character, u32 slot);
void RollHolo(u32 hud, u32 character);

}  // namespace Driver
}  // namespace Pulsar

#endif
