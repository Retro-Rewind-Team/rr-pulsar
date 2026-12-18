#ifndef _HOLOCHARACTERS_
#define _HOLOCHARACTERS_

#include <Driver/CustomCharacters.hpp>
#include <core/egg/mem/Heap.hpp>

namespace Pulsar {
namespace Driver {

enum {
    HOLO_ODDS = 2048,
    HOLO_SAMPLE_COUNT = 2048,
    HOLO_FAMILY_COUNT = 12,
    HOLO_COLOR_CACHE_SIZE = 0x400,
    HOLO_NAME_COLOR = 0x11
};

// Nudge secondary hues toward 90, 120 or 180 degrees from the primary.
const s8 HOLO_HARMONY[HOLO_FAMILY_COUNT] = {0, 0, 1, 0, 0, 1, 0, -1, 0, 0, -1, 0};
const float HOLO_HUE_SHIFTS[] = {60.0f, 90.0f, 120.0f, 150.0f, 180.0f, 210.0f, 240.0f, 270.0f, 300.0f};
const u32 HOLO_HUE_SHIFT_COUNT = sizeof(HOLO_HUE_SHIFTS) / sizeof(HOLO_HUE_SHIFTS[0]);
struct HoloRegion {
    u16 left, top, right, bottom;
};

struct HoloLayout {
    const char *name;
    u16 width, height;
    HoloRegion regions[7];
    const char *eye;
    u16 eyeWidth, eyeHeight;
    bool fullShift;
    u8 slot;
    // A nonzero tolerance lets matching colors shift inside protected regions.
    u16 sharedHue;
    u8 hueTolerance;
};

// Base-level pixel bounds, exclusive on the right and bottom.
const HoloLayout HOLO_LAYOUTS[] = {
    {"funky_all", 256, 128, {{0, 0, 36, 24}, {128, 44, 148, 76}}},
    {"funky_kong_tx_64", 256, 128, {{0, 0, 36, 24}, {128, 44, 148, 76}}},
    {"noko_all_tx", 256, 256, {{76, 188, 108, 236}}, "noko_eye.0", 128, 128},
    {"noko_all_tx", 256, 256, {{0, 0, 128, 168}, {128, 68, 144, 168}, {0, 168, 120, 256}}, "noko_eye.0", 32, 64},
    {"noko_all_tx", 256, 128, {{0, 0, 256, 52}, {92, 92, 156, 128}}},
    {"pata_all_tx", 256, 128, {{0, 0, 256, 52}, {80, 88, 156, 128}, {0, 112, 32, 124}}},
    {"jugem_all", 256, 256, {{0, 0, 256, 256}}, nullptr, 0, 0, false, 0, 0, 20},
    {"nokonoko_tx_64", 64, 64, {{20, 0, 48, 32}}},
    {"nokonoko_tx_64", 64, 32, {{20, 0, 48, 16}}},
    {"patapata_tx_64", 64, 64, {{20, 0, 48, 32}}},
    {"bro_all", 256, 256, {{128, 0, 256, 184}, {208, 184, 256, 256}, {72, 184, 208, 208}, {0, 16, 84, 168}}},
    {"koppa_jr_all_tx", 256, 256, {{0, 64, 88, 128}, {92, 0, 192, 64}}},
    {"karonnew", 256, 128, {}, nullptr, 0, 0, true, 2},
    {"ka_tx_64", 64, 64, {}, nullptr, 0, 0, true, 2},
    {"kuribo_all_tx", 32, 128, {{0, 64, 32, 128}}, nullptr, 0, 0, true},
    {"signboard_all", 64, 64, {{0, 0, 64, 8}}, nullptr, 0, 0, true},
    {"Body", 256, 256, {}, "Jaxi_Eye", 64, 64, true},
    {"donkey_all", 256, 128, {{96, 96, 124, 128}, {0, 0, 64, 128}}},
    {"diddy_all", 256, 128, {{160, 0, 256, 64}, {128, 64, 256, 128}, {0, 32, 64, 56}, {76, 36, 112, 52}, {80, 68, 100, 92}, {116, 64, 128, 68}, {0, 64, 20, 68}}},
    {"diddy_tx_64", 64, 64, {{0, 0, 16, 16}, {44, 0, 64, 28}}},
    {"dixie_all", 256, 128, {{204, 44, 256, 128}, {136, 116, 208, 128}, {132, 44, 152, 64}}},
    {"yoshi_all", 256, 128, {{84, 0, 124, 40}, {84, 56, 124, 84}}, nullptr, 0, 0, true, 2},
    {"yoshi_all", 256, 128, {{168, 0, 248, 40}, {168, 56, 248, 84}}},
    {"yoshi_all", 256, 256, {{84, 0, 124, 40}, {84, 56, 124, 84}}, "yoshi_eye.0", 32, 64},
    {"peach_all", 256, 128, {{128, 0, 192, 32}, {144, 64, 256, 128}, {224, 32, 256, 64}, {112, 32, 144, 56}}},
    {"peach_bike_suit_all_belt_2", 256, 128, {{144, 28, 256, 128}}},
    {"peach_tx_64", 64, 64, {{0, 0, 64, 32}}},
    {"peach_bike_suit_tx_6432", 32, 64, {{0, 0, 32, 32}}},
    {"Body", 512, 512, {{256, 128, 480, 276}, {332, 272, 432, 412}, {260, 0, 296, 32}, {140, 196, 244, 336}, {208, 128, 260, 212}, {432, 244, 480, 324}}, "peach_eye.0", 128, 128, true, 0, 32, 9},
    {"daisy_all", 256, 128, {{128, 0, 208, 32}, {144, 64, 256, 128}, {224, 32, 256, 64}}},
    {"daisy_bike_suit_all", 256, 128, {{144, 28, 256, 128}}},
    {"daisy_tx_6432", 256, 128, {{144, 28, 256, 128}}},
    {"daisy_all", 128, 128, {{0, 0, 36, 76}, {32, 32, 72, 64}}},
    {"daisy_all", 64, 128, {{0, 64, 64, 128}}},
    {"daisy_bike_suit_all", 64, 128, {{0, 64, 64, 128}}},
    {"rosetta_all", 256, 128, {{144, 32, 256, 128}, {124, 32, 144, 52}}},
    {"rosetta_bike_suit_all", 256, 128, {{144, 32, 256, 128}, {124, 32, 144, 52}}},
    {"rosetta_all", 256, 256, {{144, 160, 256, 256}}},
    {"rosetta_bike_suit_all", 256, 256, {{144, 160, 256, 256}}},
    {"pauline_all", 256, 256, {{100, 0, 256, 28}, {120, 28, 256, 164}, {112, 160, 256, 216}, {192, 216, 256, 256}, {0, 0, 44, 24}, {72, 164, 112, 172}}},
    {"pauline_bike_suit_all", 256, 256, {{100, 0, 256, 28}, {120, 28, 256, 164}, {192, 164, 256, 256}, {0, 24, 104, 84}, {0, 0, 44, 24}}},
    {"body2", 256, 128, {{180, 52, 256, 128}}},
    {"body2bdscoat", 256, 128, {{180, 52, 256, 128}}},
    {"bpc_cherub", 256, 128, {{160, 0, 256, 68}, {180, 68, 256, 84}, {164, 84, 256, 128}}},
    {"bbrosetta_alb", 256, 128, {{100, 40, 240, 112}}},
    {"mario_all", 256, 128, {{0, 96, 24, 128}, {24, 48, 76, 128}, {40, 0, 76, 48}}},
    {"mario_all", 128, 128, {{0, 0, 128, 60}}},
    {"Body", 128, 256, {{60, 92, 128, 240}}, "daisy_eye.0", 64, 64},
    {"waluigi_all", 256, 128, {{0, 80, 128, 128}, {128, 64, 256, 96}}, "waluigi_eye.0", 32, 128, true},
    {"waluigi_tx_64", 64, 64, {{48, 0, 64, 32}, {0, 32, 48, 48}, {0, 48, 32, 64}}, "waluigi_eye.0", 32, 128, true},
    {"waluigi_all", 256, 128, {{72, 48, 100, 64}}, "waluigi_eye.0", 64, 32},
    {"waluigi_all", 256, 128, {{72, 48, 100, 64}}, "waluigi_eye.0", 64, 64},
    {"wario_cowboy", 128, 128, {{88, 32, 116, 52}}},
    {"wario_hiker", 128, 128, {{88, 32, 116, 52}}},
    {"wario_all", 256, 128, {{192, 92, 256, 128}, {64, 52, 132, 64}, {96, 96, 128, 128}}},
};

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
};

struct HoloColors {
    u32 cache[HOLO_COLOR_CACHE_SIZE];
    const HoloSkin *skin;
    float cosine;
    float sine;
    float gold;
    bool fullShift;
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
