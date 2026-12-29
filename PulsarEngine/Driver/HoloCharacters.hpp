#ifndef _HOLOCHARACTERS_
#define _HOLOCHARACTERS_

#include <Driver/CustomCharacters.hpp>
#include <core/egg/mem/Heap.hpp>

namespace Pulsar {
namespace Driver {

enum {
#ifdef HOLO_BETA
    HOLO_ODDS = 4,
#else
    HOLO_ODDS = 1024,
#endif
    HOLO_FILE_MAGIC = 0x53484e59,  // SHNY
    HOLO_RULE_LIMIT = 8,
    HOLO_SAMPLE_COUNT = 2048,
    HOLO_FAMILY_COUNT = 12,
    HOLO_COLOR_CACHE_SIZE = 0x400,
    HOLO_NAME_COLOR = 0x11
};

// Nudge secondary hues toward 90, 120 or 180 degrees from the primary.
const s8 HOLO_HARMONY[HOLO_FAMILY_COUNT] = {0, 0, 1, 0, 0, 1, 0, -1, 0, 0, -1, 0};
const float HOLO_HUE_SHIFTS[] = {60.0f, 90.0f, 120.0f, 150.0f, 180.0f, 210.0f, 240.0f, 270.0f, 300.0f};
const u32 HOLO_HUE_SHIFT_COUNT = sizeof(HOLO_HUE_SHIFTS) / sizeof(HOLO_HUE_SHIFTS[0]);

enum HoloGold {
    HOLO_GOLD_AUTO,
    HOLO_GOLD_OFF,
    HOLO_GOLD_ON
};

enum HoloMode {
    HOLO_PRESERVE = 1,
    HOLO_SHIFT,
    HOLO_FULL_SHIFT,
    HOLO_SOLID_GOLD
};

struct HoloRegion {
    u16 left, top, right, bottom;
};

struct HoloLayout {
    char name[32];  // A trailing * matches a texture prefix.
    u16 width, height;  // Zero matches any dimension.
    u8 mode;
    u8 hueTolerance;
    u16 sharedHue;
    HoloRegion regions[7];  // Protected CMPR rectangles in base-level pixels, exclusive right and bottom.
};
size_assert(HoloLayout, 0x60);

struct HoloFile {
    u32 magic;
    u8 roll;  // One-based hue rank, zero selects the best score.
    u8 gold;
    u8 version;
    u8 count;  // Version 1 appends this many HoloLayout records.
};
size_assert(HoloFile, 8);

struct HoloTexture {
    const HoloLayout *layout;
    float eyeHue;
    bool fullShift;
};

struct HoloFamily {
    float weight;
    float strength;
    float lab[3];
};

struct HoloSkin {
    u8 shift;
    u8 gold;
    u8 families[3];
    const HoloFile *file;
};

struct HoloColors {
    u32 cache[HOLO_COLOR_CACHE_SIZE];
    const HoloSkin *skin;
    float cosine;
    float sine;
    float gold;
    bool fullShift;
    bool solidGold;
};

struct HoloTint {
    float hue;
    float weight;
    float neutral;
};

bool ChooseHoloColors(u32 character, u32 slot, const void *menuModel, EGG::Heap *heap);
void RecolorHoloModel(void *brres, u32 character, u32 slot, EGG::Heap *loaderHeap = nullptr);
void RollHolo(u32 hud, u32 character);

}  // namespace Driver
}  // namespace Pulsar

#endif
