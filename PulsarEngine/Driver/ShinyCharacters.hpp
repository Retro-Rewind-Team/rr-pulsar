#ifndef _SHINYCHARACTERS_
#define _SHINYCHARACTERS_

#include <Driver/CustomCharacters.hpp>
#include <core/egg/mem/Heap.hpp>

namespace Pulsar {
namespace Driver {

enum {
#ifdef SHINY_BETA
    SHINY_ODDS = 4,
#else
    SHINY_ODDS = 512,
#endif
    SHINY_SPARKLE_DELAY = 30,
    SHINY_SPARKLE_FRAMES = 30,
    SHINY_FILE_MAGIC = 0x53484e59,  // SHNY
    SHINY_CUSTOM_HUE = 2,
    SHINY_COLOR_SETTINGS = 3,
    SHINY_RANKED_HUE = 0xffff,
    SHINY_RULE_LIMIT = 8,
    SHINY_SAMPLE_COUNT = 2048,
    SHINY_FAMILY_COUNT = 12,
    SHINY_COLOR_CACHE_SIZE = 0x400,
    SHINY_NAME_COLOR = 0x11
};

// Nudge secondary hues toward 90, 120 or 180 degrees from the primary.
const s8 SHINY_HARMONY[SHINY_FAMILY_COUNT] = {0, 0, 1, 0, 0, 1, 0, -1, 0, 0, -1, 0};
const float SHINY_HUE_SHIFTS[] = {60.0f, 90.0f, 120.0f, 150.0f, 180.0f, 210.0f, 240.0f, 270.0f, 300.0f};
const u32 SHINY_HUE_SHIFT_COUNT = sizeof(SHINY_HUE_SHIFTS) / sizeof(SHINY_HUE_SHIFTS[0]);

enum ShinyGold {
    SHINY_GOLD_AUTO,
    SHINY_GOLD_OFF,
    SHINY_GOLD_ON
};

enum ShinyMode {
    SHINY_PRESERVE = 1,
    SHINY_SHIFT,
    SHINY_FULL_SHIFT,
    SHINY_SOLID_GOLD
};

struct ShinyRegion {
    u16 left, top, right, bottom;
};

struct ShinyLayout {
    char name[32];  // A trailing * matches a texture prefix.
    u16 width, height;  // Zero matches any dimension.
    u8 mode;
    u8 reserved[3];
    ShinyRegion regions[7];  // Protected CMPR rectangles in base-level pixels, exclusive right and bottom.
};
size_assert(ShinyLayout, 0x60);

struct ShinySettings {
    u16 hue;
    u8 saturation;
    u8 fullShift;
};
size_assert(ShinySettings, 4);

struct ShinyFile {
    u32 magic;
    u8 roll;  // One-based hue rank, zero selects the best score.
    u8 gold;
    u8 version;
    u8 count;

    const ShinyLayout *LayoutsEnd() const {
        return reinterpret_cast<const ShinyLayout *>(this + 1) + count;
    }

    const ShinySettings *Settings() const {
        return version == SHINY_COLOR_SETTINGS ? reinterpret_cast<const ShinySettings *>(LayoutsEnd()) : 0;
    }

    u16 CustomHue() const {
        if (version < SHINY_CUSTOM_HUE)
            return SHINY_RANKED_HUE;
        return *reinterpret_cast<const u16 *>(LayoutsEnd());
    }
};
size_assert(ShinyFile, 8);

struct ShinyTexture {
    const ShinyLayout *layout;
    float eyeHue;
    bool fullShift;
};

struct ShinyFamily {
    float weight;
    float strength;
    float lab[3];
};

struct ShinySkin {
    u16 shift;
    u8 gold;
    u8 families[3];
    const ShinyFile *file;
};

struct ShinyColors {
    u32 cache[SHINY_COLOR_CACHE_SIZE];
    const ShinySkin *skin;
    float cosine;
    float sine;
    float gold;
    float saturation;
    bool fullShift;
    bool solidGold;
};

struct ShinyTint {
    float hue;
    float weight;
    float neutral;
};

bool ChooseShinyColors(u32 character, u32 slot, const void *menuModel, EGG::Heap *heap);
void RecolorShinyModel(void *brres, u32 character, u32 slot, EGG::Heap *loaderHeap = nullptr, bool raceDriver = false);
void RollShiny(u32 hud, u32 character);

}  // namespace Driver
}  // namespace Pulsar

#endif
