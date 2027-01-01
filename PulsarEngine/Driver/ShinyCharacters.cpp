#include <Driver/ShinyCharacters.hpp>
#include <GlobalFunction.hpp>
#include <IO/Patches.hpp>
#include <IO/RRUnlock.hpp>
#include <Network/Rating/RatingMulti.hpp>
#include <Network/Settings/SelectionRestrictions.hpp>
#include <PulsarSystem.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>
#include <MarioKartWii/Audio/RSARPlayer.hpp>
#include <MarioKartWii/Effect/PlayerEffects.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/System/Random.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <core/egg/DVD/DvdRipper.hpp>
#include <core/nw4r/g3d/res/ResFile.hpp>
#include <core/nw4r/g3d/res/ResTex.hpp>
#include <core/rvl/OS/OSCache.hpp>
#include <include/c_math.h>
#include <include/c_string.h>

namespace Pulsar {
namespace Driver {

static ShinySkin skins[CHARACTER_COUNT][MAX_CUSTOM_CHARACTER_SLOTS + 1];
static ShinyColors mainColors;
static ShinyColors loaderColors;
static u8 shinyUnlockHuds;
static u8 shinyUnlockFrames;

static float Smoothstep(float edge0, float edge1, float value) {
    float t = (value - edge0) / (edge1 - edge0);
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return t * t * (3.0f - 2.0f * t);
}

static void UnpackColor(u16 color, float rgb[3]) {
    rgb[0] = (color >> 11) / 31.0f;
    rgb[1] = (color >> 5 & 63) / 63.0f;
    rgb[2] = (color & 31) / 31.0f;
}

static ShinyTint GetShinyTint(const float rgb[3], bool fullShift = false) {
    const float high = rgb[0] > rgb[1] ? (rgb[0] > rgb[2] ? rgb[0] : rgb[2]) : (rgb[1] > rgb[2] ? rgb[1] : rgb[2]);
    const float low = rgb[0] < rgb[1] ? (rgb[0] < rgb[2] ? rgb[0] : rgb[2]) : (rgb[1] < rgb[2] ? rgb[1] : rgb[2]);
    const float chroma = high - low;
    ShinyTint tint = {0.0f, 0.0f, 1.0f};
    if (chroma == 0.0f)
        return tint;
    if (high == rgb[0]) {
        tint.hue = (rgb[1] - rgb[2]) / chroma;
        if (tint.hue < 0.0f)
            tint.hue += 6.0f;
    } else if (high == rgb[1]) {
        tint.hue = (rgb[2] - rgb[0]) / chroma + 2.0f;
    } else {
        tint.hue = (rgb[0] - rgb[1]) / chroma + 4.0f;
    }
    tint.hue *= 60.0f;
    const float saturation = chroma / high;
    const float warm = Smoothstep(0.0f, 7.0f, tint.hue) * (1.0f - Smoothstep(42.0f, 55.0f, tint.hue));
    const float skin = fullShift ? 0.0f : warm * (1.0f - Smoothstep(0.67f, 0.83f, saturation));
    tint.weight = Smoothstep(0.10f, 0.26f, saturation) * Smoothstep(0.06f, 0.16f, high) * (1.0f - skin);
    tint.neutral = (1.0f - Smoothstep(0.04f, 0.16f, saturation)) * (1.0f - skin * Smoothstep(0.02f, 0.09f, saturation));
    return tint;
}

static float LinearChannel(float value) {
    return value <= 0.04045f ? value / 12.92f : static_cast<float>(pow((value + 0.055f) / 1.055f, 2.4));
}

static void RGBToOklab(const float rgb[3], float lab[3]) {
    const float r = LinearChannel(rgb[0]);
    const float g = LinearChannel(rgb[1]);
    const float b = LinearChannel(rgb[2]);
    const float l = pow(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b, 1.0 / 3.0);
    const float m = pow(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b, 1.0 / 3.0);
    const float s = pow(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b, 1.0 / 3.0);
    lab[0] = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
    lab[1] = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
    lab[2] = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
}

static void OklabToLinear(float lightness, float a, float b, float rgb[3]) {
    const float l = lightness + 0.3963377774f * a + 0.2158037573f * b;
    const float m = lightness - 0.1055613458f * a - 0.0638541728f * b;
    const float s = lightness - 0.0894841775f * a - 1.2914855480f * b;
    const float l3 = l * l * l;
    const float m3 = m * m * m;
    const float s3 = s * s * s;
    rgb[0] = 4.0767416621f * l3 - 3.3077115913f * m3 + 0.2309699292f * s3;
    rgb[1] = -1.2684380046f * l3 + 2.6097574011f * m3 - 0.3413193965f * s3;
    rgb[2] = -0.0041960863f * l3 - 0.7034186147f * m3 + 1.7076147010f * s3;
}

static u16 PackChannel(float linear, u32 max) {
    linear = linear < 0.0f ? 0.0f : linear > 1.0f ? 1.0f : linear;
    const float value = linear <= 0.0031308f ? 12.92f * linear : 1.055f * static_cast<float>(pow(linear, 1.0 / 2.4)) - 0.055f;
    return static_cast<u16>(value * max + 0.5f);
}

static float FamilyAdjustment(const ShinySkin &skin, float hue) {
    float adjustment = 0.0f;
    for (u32 i = 1; i < 3; ++i) {
        if (skin.families[i] == SHINY_FAMILY_COUNT)
            break;
        const u32 distance = (skin.families[i] + SHINY_FAMILY_COUNT - skin.families[0]) % SHINY_FAMILY_COUNT;
        float delta = hue - skin.families[i] * 30.0f;
        if (delta < 0.0f)
            delta = -delta;
        if (delta > 180.0f)
            delta = 360.0f - delta;
        const float strength = 1.0f - Smoothstep(15.0f, 45.0f, delta);
        adjustment += SHINY_HARMONY[distance] * strength * (i == 1 ? 0.16f : 0.10f);
    }
    return adjustment;
}

static bool FitsRGB(const float rgb[3]) {
    return rgb[0] >= -0.002f && rgb[0] <= 1.002f && rgb[1] >= -0.002f && rgb[1] <= 1.002f && rgb[2] >= -0.002f && rgb[2] <= 1.002f;
}

static float ShadeShinyColor(const float lab[3], float weight, float gold, float cosine, float sine, float adjustment, float result[3], float rgb[3], float saturation = 1.0f) {
    const float light = lab[0];
    const float midtone = 4.0f * light * (1.0f - light);
    const float a = lab[1] * cosine - lab[2] * sine;
    const float b = lab[1] * sine + lab[2] * cosine;
    const float bend = adjustment + 0.09f * (2.0f * light - 1.0f) * a * 4.0f;
    const float scale = 1.0f - 0.5f * bend * bend;
    result[0] = light + 0.13f * b * midtone * weight;
    result[1] = lab[1] + (a * scale - b * bend - lab[1]) * weight;
    result[2] = lab[2] + (b * scale + a * bend - lab[2]) * weight;
    if (gold > 0.0f) {
        const float highlight = Smoothstep(0.35f, 0.90f, light);
        const float chroma = 0.14f * Smoothstep(0.12f, 0.65f, light) * (1.0f - Smoothstep(0.76f, 1.0f, light));
        result[1] += (chroma * (0.55f - 0.56f * highlight) - result[1]) * gold;
        result[2] += (chroma * (0.81f + 0.19f * highlight) - result[2]) * gold;
    }
    result[1] *= saturation;
    result[2] *= saturation;
    OklabToLinear(result[0], result[1], result[2], rgb);
    if (FitsRGB(rgb))
        return 1.0f;

    // Keep the hue and lightness while finding the strongest displayable chroma.
    float low = 0.0f;
    float high = 1.0f;
    for (u32 i = 0; i < 5; ++i) {
        const float test = (low + high) * 0.5f;
        OklabToLinear(result[0], result[1] * test, result[2] * test, rgb);
        if (FitsRGB(rgb))
            low = test;
        else
            high = test;
    }
    result[1] *= low;
    result[2] *= low;
    OklabToLinear(result[0], result[1], result[2], rgb);
    return low;
}

static u16 ShiftColor(ShinyColors &colors, u16 color) {
    u32 &cached = colors.cache[(color ^ color >> 6) & (SHINY_COLOR_CACHE_SIZE - 1)];
    if (cached >> 16 == color)
        return cached & 0xffff;
    float rgb[3];
    UnpackColor(color, rgb);
    ShinyTint tint = {0.0f, 0.0f, 1.0f};
    if (!colors.solidGold)
        tint = GetShinyTint(rgb, colors.fullShift);
    const float gold = colors.solidGold ? 1.0f : colors.gold * tint.neutral;
    u16 shifted = color;
    if (tint.weight > 0.001f || gold > 0.001f || colors.saturation != 1.0f) {
        float lab[3], result[3];
        RGBToOklab(rgb, lab);
        ShadeShinyColor(lab, tint.weight, gold, colors.cosine, colors.sine, tint.weight > 0.0f ? FamilyAdjustment(*colors.skin, tint.hue) : 0.0f, result, rgb, colors.saturation);
        shifted = PackChannel(rgb[0], 31) << 11 | PackChannel(rgb[1], 63) << 5 | PackChannel(rgb[2], 31);
    }
    cached = static_cast<u32>(color) << 16 | shifted;
    return shifted;
}

static u16 ShiftRGB5A3(ShinyColors &colors, u16 texel) {
    if (texel & 0x8000) {
        const u16 r = texel >> 10 & 31;
        const u16 g = texel >> 5 & 31;
        const u16 b = texel & 31;
        const u16 color = ShiftColor(colors, r << 11 | (g << 1 | g >> 4) << 5 | b);
        return 0x8000 | (color >> 11) << 10 | (color >> 6 & 31) << 5 | (color & 31);
    }
    const u16 r = texel >> 8 & 15;
    const u16 g = texel >> 4 & 15;
    const u16 b = texel & 15;
    const u16 color = ShiftColor(colors, (r << 1 | r >> 3) << 11 | (g << 2 | g >> 2) << 5 | (b << 1 | b >> 3));
    return (texel & 0x7000) | (color >> 12) << 8 | (color >> 7 & 15) << 4 | (color >> 1 & 15);
}

static bool MatchesShinyHue(const ShinyTint &tint, float hue) {
    float distance = tint.hue - hue;
    if (distance < 0.0f)
        distance = -distance;
    return tint.weight > 0.0f && (distance <= 30.0f || distance >= 330.0f);
}

static u16 ShiftMatchingColor(ShinyColors &colors, u16 color, float hue) {
    float rgb[3];
    UnpackColor(color, rgb);
    return MatchesShinyHue(GetShinyTint(rgb, colors.fullShift), hue) ? ShiftColor(colors, color) : color;
}

static void ShiftCMPRBlock(ShinyColors &colors, u16 *block, float hue = -1.0f, u16 protectedMask = 0) {
    u32 indices = *reinterpret_cast<u32 *>(block + 2);
    u16 first = block[0], second = block[1];
    const bool opaque = first > second;
    if (protectedMask) {
        if (protectedMask == 0xffff)
            return;
        u32 fixed = 0, editable = 0;
        for (u32 i = 0; i < 16; ++i) {
            const u32 index = indices >> (30 - i * 2) & 3;
            if (!opaque && index == 3)
                continue;
            const u32 endpoints = index < 2 ? 1u << index : 3;
            if (protectedMask & (1u << i))
                fixed |= endpoints;
            else
                editable |= endpoints;
        }
        if (fixed == 3 || !editable)
            return;
        // Split a shared solid color between the two endpoints.
        if (fixed && fixed == editable) {
            if (fixed == 1)
                second = first;
            else
                first = second;
            for (u32 i = 0; i < 16; ++i) {
                const u32 bit = 30 - i * 2;
                if (!(protectedMask & (1u << i)) && (indices >> bit & 3) < 2)
                    indices ^= 1u << bit;
            }
        }
        if (!(fixed & 1))
            first = ShiftColor(colors, first);
        if (!(fixed & 2))
            second = ShiftColor(colors, second);
        if (opaque && first == second)
            return;
    } else {
        first = hue < 0.0f ? ShiftColor(colors, first) : ShiftMatchingColor(colors, first, hue);
        second = hue < 0.0f ? ShiftColor(colors, second) : ShiftMatchingColor(colors, second, hue);
    }
    // CMPR picks 4-colour or 3-colour + transparent mode from the endpoint order, so the order must survive.
    if (opaque ? first < second : first > second) {
        const u16 swap = first;
        first = second;
        second = swap;
        indices ^= opaque ? 0x55555555 : ~indices >> 1 & 0x55555555;
    }
    if (opaque && first == second) {
        // Change only the blue low bit to avoid borrowing across RGB565 channels.
        if (first & 1)
            --second;
        else
            ++first;
    }
    *reinterpret_cast<u32 *>(block + 2) = indices;
    block[0] = first;
    block[1] = second;
}

static u32 TexelSize(u32 width, u32 height, u32 format, u32 levels) {
    const u32 tile = format == GX::GX_TF_CMPR ? 8 : 4;
    const u32 bits = format == GX::GX_TF_CMPR ? 4 : 16;
    u32 size = 0;
    for (u32 level = 0; level < levels; ++level) {
        size += (width + tile - 1) / tile * tile * ((height + tile - 1) / tile * tile) * bits / 8;
        width = width > 1 ? width >> 1 : 1;
        height = height > 1 ? height >> 1 : 1;
    }
    return size;
}

static bool IsProtectedBlock(const ShinyLayout &layout, u32 x, u32 y, u32 size) {
    for (u32 i = 0; i < sizeof(layout.regions) / sizeof(layout.regions[0]); ++i) {
        const ShinyRegion &region = layout.regions[i];
        if (region.right == 0)
            break;
        if (x < region.right && x + size > region.left && y < region.bottom && y + size > region.top)
            return true;
    }
    return false;
}

static void RecolorTexture(ShinyColors &colors, u16 *texels, u32 width, u32 height, u32 format, u32 levels, const ShinyTexture &texture) {
    const ShinyLayout *layout = texture.layout;
    const bool solidGold = !texture.fullShift && layout && layout->mode == SHINY_SOLID_GOLD;
    if (colors.fullShift != texture.fullShift || colors.solidGold != solidGold) {
        colors.solidGold = solidGold;
        colors.fullShift = texture.fullShift;
        memset(colors.cache, 0, sizeof(colors.cache));
    }
    if (format != GX::GX_TF_CMPR && layout && layout->regions[0].right) {
        for (u32 level = 0; level < levels; ++level) {
            for (u32 y = 0; y < height; y += 4) {
                for (u32 x = 0; x < width; x += 4) {
                    for (u32 i = 0; i < 16; ++i, ++texels) {
                        if (!IsProtectedBlock(*layout, (x + i % 4) << level, (y + i / 4) << level, 1u << level))
                            *texels = format == GX::GX_TF_RGB565 ? ShiftColor(colors, *texels) : ShiftRGB5A3(colors, *texels);
                    }
                }
            }
            width = width > 1 ? width >> 1 : 1;
            height = height > 1 ? height >> 1 : 1;
        }
        return;
    }
    if (format == GX::GX_TF_CMPR && layout && layout->regions[0].right) {
        // GX stores four 4x4 CMPR blocks in each 8x8 tile.
        for (u32 level = 0; level < levels; ++level) {
            for (u32 y = 0; y < height; y += 8) {
                for (u32 x = 0; x < width; x += 8) {
                    for (u32 block = 0; block < 4; ++block) {
                        const u32 left = (x + (block & 1) * 4) << level;
                        const u32 top = (y + (block >> 1) * 4) << level;
                        u16 mask = 0;
                        if (IsProtectedBlock(*layout, left, top, 4u << level)) {
                            for (u32 i = 0; i < 16; ++i) {
                                if (IsProtectedBlock(*layout, left + ((i % 4) << level), top + ((i / 4) << level), 1u << level))
                                    mask |= 1u << i;
                            }
                        }
                        ShiftCMPRBlock(colors, texels, -1.0f, mask);
                        texels += 4;
                    }
                }
            }
            width = width > 1 ? width >> 1 : 1;
            height = height > 1 ? height >> 1 : 1;
        }
        return;
    }
    const u32 count = TexelSize(width, height, format, levels) / 2;
    if (format == GX::GX_TF_CMPR) {
        for (u32 block = 0; block < count; block += 4) ShiftCMPRBlock(colors, texels + block, texture.eyeHue);
    } else if (format == GX::GX_TF_RGB565) {
        for (u32 texel = 0; texel < count; ++texel) texels[texel] = ShiftColor(colors, texels[texel]);
    } else if (format == GX::GX_TF_RGB5A3) {
        for (u32 texel = 0; texel < count; ++texel) texels[texel] = ShiftRGB5A3(colors, texels[texel]);
    }
}

static float SampleShinyColor(const nw4r::g3d::ResTexData &tex, u32 x, u32 y, float rgb[3]) {
    const u16 *data = reinterpret_cast<const u16 *>(reinterpret_cast<const u8 *>(&tex) + tex.offsetToTexData);
    const u32 pixel = (y & 3) * 4 + (x & 3);
    if (tex.fmt == GX::GX_TF_CMPR) {
        const u32 tile = (y / 8) * ((tex.width + 7) / 8) + x / 8;
        const u16 *block = data + tile * 16 + (y & 4) * 2 + (x & 4);
        const u32 index = block[2 + pixel / 8] >> (14 - 2 * (pixel & 7)) & 3;
        if (index < 2) {
            UnpackColor(block[index], rgb);
        } else {
            const bool opaque = block[0] > block[1];
            if (!opaque && index == 3)
                return 0.0f;
            const float blend = !opaque ? 0.5f : index == 2 ? 0.375f : 0.625f;
            float other[3];
            UnpackColor(block[0], rgb);
            UnpackColor(block[1], other);
            for (u32 i = 0; i < 3; ++i) rgb[i] += (other[i] - rgb[i]) * blend;
        }
        return 1.0f;
    }
    const u32 tile = (y / 4) * ((tex.width + 3) / 4) + x / 4;
    const u16 color = data[tile * 16 + pixel];
    if (tex.fmt == GX::GX_TF_RGB565) {
        UnpackColor(color, rgb);
    } else if (color & 0x8000) {
        rgb[0] = (color >> 10 & 31) / 31.0f;
        rgb[1] = (color >> 5 & 31) / 31.0f;
        rgb[2] = (color & 31) / 31.0f;
    } else {
        rgb[0] = (color >> 8 & 15) / 15.0f;
        rgb[1] = (color >> 4 & 15) / 15.0f;
        rgb[2] = (color & 15) / 15.0f;
        return (color >> 12) / 7.0f;
    }
    return 1.0f;
}

static float EyeBackgroundHue(const nw4r::g3d::ResTexData &tex) {
    u8 counts[SHINY_FAMILY_COUNT] = {};
    u32 best = 0;
    u32 visible = 0;
    for (u32 i = 0; i < 16; ++i) {
        const u32 position = (i & 3) * 2 + 1;
        const u32 x = i < 8 ? position * tex.width / 8 : i < 12 ? 0 : tex.width - 1;
        const u32 y = i >= 8 ? position * tex.height / 8 : i < 4 ? 0 : tex.height - 1;
        float rgb[3];
        if (SampleShinyColor(tex, x, y, rgb) == 0.0f)
            continue;
        ++visible;
        const ShinyTint tint = GetShinyTint(rgb);
        if (tint.weight < 0.75f)
            continue;
        const u32 family = static_cast<u32>(tint.hue / 30.0f + 0.5f) % SHINY_FAMILY_COUNT;
        if (++counts[family] > counts[best])
            best = family;
    }
    if (counts[best] < 5 || counts[best] * 2 < visible)
        return -1.0f;
    return best * 30.0f;
}

static bool ValidShinyFile(const ShinyFile &file, u32 size) {
    if (file.magic != SHINY_FILE_MAGIC || file.gold > SHINY_GOLD_ON)
        return false;
    if (file.version == 0)
        return size == sizeof(ShinyFile) && file.count == 0;
    const u32 extra = file.version == SHINY_COLOR_SETTINGS ? sizeof(ShinySettings) : file.version == SHINY_CUSTOM_HUE ? sizeof(u16) : 0;
    if (file.version > SHINY_COLOR_SETTINGS || file.count > SHINY_RULE_LIMIT || size != sizeof(ShinyFile) + file.count * sizeof(ShinyLayout) + extra)
        return false;
    const ShinySettings *settings = file.Settings();
    if (settings && (settings->saturation > 200 || settings->fullShift > 1))
        return false;
    const u16 hue = file.CustomHue();
    if (hue >= 360 && (file.version == SHINY_CUSTOM_HUE || hue != SHINY_RANKED_HUE))
        return false;
    const ShinyLayout *layouts = reinterpret_cast<const ShinyLayout *>(&file + 1);
    for (u32 i = 0; i < file.count; ++i) {
        const ShinyLayout &layout = layouts[i];
        if (!layout.name[0] || layout.name[sizeof(layout.name) - 1] || layout.mode < SHINY_PRESERVE || layout.mode > SHINY_SOLID_GOLD)
            return false;
        for (u32 j = 0; j < sizeof(layout.regions) / sizeof(layout.regions[0]); ++j) {
            const ShinyRegion &region = layout.regions[j];
            if (!region.right)
                break;
            if (region.left >= region.right || region.top >= region.bottom || region.right > layout.width || region.bottom > layout.height)
                return false;
        }
    }
    return true;
}

static const ShinyLayout *FindShinyLayout(const ShinyFile &file, const char *name, u32 width, u32 height, ShinyLayout *scaled) {
    const ShinyLayout *layouts = reinterpret_cast<const ShinyLayout *>(&file + 1);
    const ShinyLayout *candidate = nullptr;
    u32 matches = 0;
    for (u32 i = 0; i < file.count; ++i) {
        const ShinyLayout &layout = layouts[i];
        const u32 length = strlen(layout.name);
        const bool prefix = layout.name[length - 1] == '*';
        if (prefix ? strncmp(name, layout.name, length - 1) != 0 : strcmp(name, layout.name) != 0)
            continue;
        if ((!layout.width || layout.width == width) && (!layout.height || layout.height == height))
            return &layout;
        if (scaled && !prefix) {
            ++matches;
            candidate = &layout;
        }
    }
    if (matches != 1)
        return nullptr;

    *scaled = *candidate;
    scaled->width = width;
    scaled->height = height;
    // Round outwards so partially covered pixels stay protected.
    for (u32 i = 0; i < sizeof(scaled->regions) / sizeof(scaled->regions[0]); ++i) {
        ShinyRegion &region = scaled->regions[i];
        if (!region.right)
            break;
        region.left = region.left * width / candidate->width;
        region.top = region.top * height / candidate->height;
        region.right = (region.right * width + candidate->width - 1) / candidate->width;
        region.bottom = (region.bottom * height + candidate->height - 1) / candidate->height;
    }
    return scaled;
}

static u32 ShinyPixelCount(const ShinyFile *file, const nw4r::g3d::ResTexData *tex, ShinyTexture &texture, ShinyLayout *scaled = nullptr) {
    const ShinySettings *settings = file ? file->Settings() : 0;
    texture.fullShift = settings && settings->fullShift;
    texture.layout = nullptr;
    texture.eyeHue = -1.0f;
    if (tex == nullptr || (tex->fmt != GX::GX_TF_CMPR && tex->fmt != GX::GX_TF_RGB565 && tex->fmt != GX::GX_TF_RGB5A3))
        return 0;
    const u32 size = tex->width * tex->height;
    const char *name = tex->offsetToName ? reinterpret_cast<const char *>(tex) + tex->offsetToName : "";
    if (file != nullptr) {
        texture.layout = FindShinyLayout(*file, name, tex->width, tex->height, scaled);
        if (texture.layout) {
            if (texture.layout->mode == SHINY_PRESERVE)
                return 0;
            texture.fullShift = texture.fullShift || texture.layout->mode == SHINY_FULL_SHIFT;
            return size;
        }
    }
    if (texture.fullShift)
        return size;
    if (strstr(name, "eye") || strstr(name, "Eye")) {
        if (size && tex->fmt == GX::GX_TF_CMPR)
            texture.eyeHue = EyeBackgroundHue(*tex);
        return texture.eyeHue < 0.0f ? 0 : size;
    }
    if (strstr(name, "hair") || strstr(name, "Hair") || strstr(name, "mouth") || strstr(name, "Mouth") || strstr(name, "tongue") || strstr(name, "Tongue") || strstr(name, "braid")
      || strstr(name, "teeth") || strcmp(name, "skin") == 0 || strcmp(name, "lm_0") == 0 || strcmp(name, "lm_1") == 0)
        return 0;
    return size;
}

static float AnalyzeShinyPalette(nw4r::g3d::ResFile &file, ShinyFamily *families, ShinySkin &skin) {
    const u32 count = file.GetResTexNumEntries();
    ShinyTexture texture;
    u32 pixels = 0;
    for (u32 i = 0; i < count; ++i) pixels += ShinyPixelCount(skin.file, file.GetResTex(i).data, texture);
    const u32 stride = (pixels + SHINY_SAMPLE_COUNT - 1) / SHINY_SAMPLE_COUNT;
    float visible = 0.0f;
    float total = 0.0f;
    if (stride == 0)
        return 0.0f;
    u32 seed = 1;
    u32 offset = stride / 2;
    u32 next = offset;
    for (u32 i = 0; i < count; ++i) {
        const nw4r::g3d::ResTexData *tex = file.GetResTex(i).data;
        const u32 size = ShinyPixelCount(skin.file, tex, texture);
        if (size == 0)
            continue;
        while (next < size) {
            // Jitter within each interval so power-of-two textures don't repeat the same columns.
            const u32 pixel = next;
            seed = seed * 1664525 + 1013904223;
            next += stride - offset;
            offset = (seed >> 8) % stride;
            next += offset;
            const u32 x = pixel % tex->width;
            const u32 y = pixel / tex->width;
            const ShinyLayout *layout = texture.layout;
            if (!texture.fullShift && layout && layout->mode == SHINY_SOLID_GOLD)
                continue;
            if (layout && IsProtectedBlock(*layout, x, y, 1))
                continue;
            float rgb[3];
            const float alpha = SampleShinyColor(*tex, x, y, rgb);
            if (alpha == 0.0f)
                continue;
            const ShinyTint tint = GetShinyTint(rgb, texture.fullShift);
            if (texture.eyeHue >= 0.0f && !MatchesShinyHue(tint, texture.eyeHue))
                continue;
            visible += alpha;
            const float weight = tint.weight * alpha;
            if (weight <= 0.001f)
                continue;
            ShinyFamily &family = families[static_cast<u32>(tint.hue / 30.0f + 0.5f) % SHINY_FAMILY_COUNT];
            float lab[3];
            RGBToOklab(rgb, lab);
            for (u32 j = 0; j < 3; ++j) family.lab[j] += weight * lab[j];
            family.strength += weight * tint.weight;
            family.weight += weight;
            total += weight;
        }
        next -= size;
    }
    for (u32 i = 0; i < SHINY_FAMILY_COUNT; ++i) {
        if (families[i].weight > 0.0f) {
            families[i].strength /= families[i].weight;
            for (u32 j = 0; j < 3; ++j) families[i].lab[j] /= families[i].weight;
        }
    }
    for (u32 role = 0; role < 3; ++role) {
        float best = 0.0f;
        skin.families[role] = SHINY_FAMILY_COUNT;
        for (u32 i = 0; i < SHINY_FAMILY_COUNT; ++i) {
            if (families[i].weight <= best)
                continue;
            bool distinct = true;
            for (u32 j = 0; j < role; ++j) {
                const u32 distance = (i + SHINY_FAMILY_COUNT - skin.families[j]) % SHINY_FAMILY_COUNT;
                if (distance <= 1 || distance == SHINY_FAMILY_COUNT - 1)
                    distinct = false;
            }
            if (distinct) {
                skin.families[role] = i;
                best = families[i].weight;
            }
        }
    }
    return visible > 0.0f ? total / visible : 0.0f;
}

static float ColorDistance(const float first[3], const float second[3]) {
    const float a = first[1] - second[1];
    const float b = first[2] - second[2];
    return a * a + b * b;
}

static float ScoreShinyShift(const ShinyFamily *families, const ShinySkin &skin, float angle) {
    const float cosine = cos(angle);
    const float sine = sin(angle);
    float penalty = 0.0f;
    float primary[3];
    for (u32 role = 0; role < 3; ++role) {
        const u32 index = skin.families[role];
        if (index == SHINY_FAMILY_COUNT)
            break;
        const ShinyFamily &family = families[index];
        float result[3], rgb[3];
        const float retained = ShadeShinyColor(family.lab, family.strength, 0.0f, cosine, sine, FamilyAdjustment(skin, index * 30.0f), result, rgb);
        float loss = 1.0f - retained;
        loss += 0.2f * (1.0f - Smoothstep(0.002f, 0.025f, ColorDistance(result, family.lab)));
        if (result[2] > 0.0f && result[1] > -0.47f * result[2] && result[1] < 1.19f * result[2])
            loss += 0.6f * (1.0f - Smoothstep(0.45f, 0.72f, result[0]));
        if (role == 0) {
            for (u32 j = 0; j < 3; ++j) primary[j] = result[j];
        } else {
            const float original = ColorDistance(families[skin.families[0]].lab, family.lab);
            const float contrast = ColorDistance(primary, result);
            if (contrast < original)
                loss += (original - contrast) / (original + 0.01f);
        }
        penalty += family.weight * loss;
    }
    return penalty;
}

static const ShinyFile *LoadShinyFile(const char *name, u32 slot) {
    const ArchivesHolder *ui = ArchiveMgr::sInstance->archivesHolders[ARCHIVE_HOLDER_UI];
    if (ui == nullptr || ui->archiveCount == 0)
        return nullptr;
    char path[0x40];
    snprintf(path, sizeof(path), "shiny/%s-%u.shiny", name, slot);
    u32 size = 0;
    const ShinyFile *file = static_cast<const ShinyFile *>(ui->archives[0].GetFile(path, &size));
    if (!file || size < sizeof(ShinyFile) || !ValidShinyFile(*file, size))
        return nullptr;

    // The UI archive is unmounted between scenes, but the skin cache survives.
    ShinyFile *copy = EGG::Heap::alloc<ShinyFile>(size, 4, System::sInstance->heap);
    if (copy)
        memcpy(copy, file, size);
    return copy;
}

static u16 ChooseShinyHue(const ShinyFamily *families, const ShinySkin &palette) {
    if (palette.file && palette.file->CustomHue() != SHINY_RANKED_HUE)
        return palette.file->CustomHue();
    const u32 roll = palette.file ? palette.file->roll : 0;
    const u32 rank = roll ? (roll - 1) % SHINY_HUE_SHIFT_COUNT : 0;
    float scores[SHINY_HUE_SHIFT_COUNT];
    u8 ranked[SHINY_HUE_SHIFT_COUNT];
    for (u32 i = 0; i < SHINY_HUE_SHIFT_COUNT; ++i) {
        scores[i] = ScoreShinyShift(families, palette, SHINY_HUE_SHIFTS[i] * (PI / 180.0f));
        u32 j = i;
        while (j && scores[i] < scores[ranked[j - 1]]) {
            ranked[j] = ranked[j - 1];
            --j;
        }
        ranked[j] = i;
    }
    return static_cast<u16>(SHINY_HUE_SHIFTS[ranked[rank]]);
}

bool ChooseShinyColors(u32 character, u32 slot, const void *menuModel, EGG::Heap *heap) {
    ShinySkin &skin = skins[character][slot];
    if (skin.shift != 0)
        return true;
    const char *name = ArchiveMgr::GetKartArchivePostfix(static_cast<CharacterId>(character));
    void *model = const_cast<void *>(menuModel);
    if (model == nullptr) {
        char path[0x80];
        snprintf(path, sizeof(path), "/Scene/Model/Driver/%s-%u.brres", name, slot);
        if (IOOverrides::ConvertPathToEntryNumWithLooseOverride(path) < 0)
            return false;
        model = EGG::DvdRipper::LoadToMainRAM(path, nullptr, heap, EGG::DvdRipper::ALLOC_FROM_HEAD, 0, nullptr, nullptr);
        if (model == nullptr)
            return false;
    }

    nw4r::g3d::ResFile file;
    file.data = static_cast<nw4r::g3d::ResFileData *>(model);
    ShinyFamily families[SHINY_FAMILY_COUNT] = {};
    ShinySkin palette = {};
    palette.file = LoadShinyFile(name, slot);
    const float coverage = AnalyzeShinyPalette(file, families, palette);
    if (menuModel == nullptr)
        EGG::Heap::free(model, heap);

    const u8 gold = palette.file ? palette.file->gold : SHINY_GOLD_AUTO;
    skin.file = palette.file;
    for (u32 i = 0; i < 3; ++i) skin.families[i] = palette.families[i];
    if (gold == SHINY_GOLD_AUTO)
        skin.gold = static_cast<u8>(255.0f * (1.0f - Smoothstep(0.04f, 0.10f, coverage)) + 0.5f);
    else
        skin.gold = gold == SHINY_GOLD_ON ? 255 : 0;
    // Both threads read skins, so the shift that marks a skin as chosen is written last.
    skin.shift = ChooseShinyHue(families, palette) + 1;
    return true;
}

void RecolorShinyModel(void *brres, u32 character, u32 slot, EGG::Heap *loaderHeap, bool raceDriver) {
    if (character >= CHARACTER_COUNT || slot == 0 || slot > MAX_CUSTOM_CHARACTER_SLOTS)
        return;
    EGG::Heap *heap = loaderHeap != nullptr ? loaderHeap : System::sInstance->heap;
    if (!ChooseShinyColors(character, slot, nullptr, heap)) {
        if (loaderHeap != nullptr)
            return;
        ChooseShinyColors(character, slot, brres, heap);
    }
    ShinyColors &colors = loaderHeap != nullptr ? loaderColors : mainColors;
    const ShinySkin &skin = skins[character][slot];
    if (colors.skin != &skin) {
        const float angle = (skin.shift - 1) * (PI / 180.0f);
        colors.skin = &skin;
        colors.cosine = cos(angle);
        colors.sine = sin(angle);
        colors.gold = skin.gold / 255.0f;
        const ShinySettings *settings = skin.file ? skin.file->Settings() : 0;
        colors.saturation = settings ? settings->saturation / 100.0f : 1.0f;
        memset(colors.cache, 0, sizeof(colors.cache));
    }
    nw4r::g3d::ResFile file;
    file.data = static_cast<nw4r::g3d::ResFileData *>(brres);
    const u32 count = file.GetResTexNumEntries();
    for (u32 i = 0; i < count; ++i) {
        nw4r::g3d::ResTexData *tex = file.GetResTex(i).data;
        ShinyTexture texture;
        ShinyLayout scaled;
        if (ShinyPixelCount(colors.skin->file, tex, texture, raceDriver ? &scaled : 0) != 0)
            RecolorTexture(colors, reinterpret_cast<u16 *>(reinterpret_cast<u8 *>(tex) + tex->offsetToTexData), tex->width, tex->height, tex->fmt, tex->mipmap_level, texture);
    }
    OS::DCStoreRange(brres, file.data->fileHeader.fileSize);
}

void RollShiny(u32 hud, u32 character) {
    if (hud >= 4 || character >= CHARACTER_COUNT || Restrictions::IsCharacterRestrictionConfigActive() || Restrictions::IsVehicleRestrictionConfigActive())
        return;
    const u32 slot = selectedSlots[hud][character];
    if (!RRUnlock::TryRollShiny(character, slot))
        return;
    static Random random;
    const float multiplier = IsPublicRoom() ? Network::GetRatingMultiplier() : 1.0f;
    if (multiplier > 1.0f) {
        if (random.NextFloat() >= multiplier / SHINY_ODDS)
            return;
    } else if (random.NextLimited(SHINY_ODDS) != 0) {
        return;
    }
    RRUnlock::UnlockShiny(character, slot);
    selectedSlots[hud][character] = slot | SHINY_SLOT_FLAG;
    shinyUnlockHuds |= 1 << hud;
}

static void ClearShinyUnlock() {
    if (shinyUnlockHuds && (shinyUnlockFrames || Section::GetSceneId(SectionMgr::sInstance->curSection->sectionId) != SCENE_ID_RACE)) {
        shinyUnlockHuds = 0;
        shinyUnlockFrames = 0;
    }
}
static SectionLoadHook clearShinyUnlock(ClearShinyUnlock);

static void UpdateShinyUnlock() {
    if (shinyUnlockFrames) {
        if (--shinyUnlockFrames == 0)
            shinyUnlockHuds = 0;
    } else if (shinyUnlockHuds && Raceinfo::sInstance->IsAtLeastStage(RACESTAGE_COUNTDOWN)) {
        shinyUnlockFrames = SHINY_SPARKLE_DELAY + SHINY_SPARKLE_FRAMES;
        Audio::RSARPlayer::sInstance->PlaySound(SOUND_ID_WIFI_WIN, 0);
    }
}
static RaceFrameHook updateShinyUnlock(UpdateShinyUnlock);

static void UpdateShinySparkles(Effects::Player *effects) {
    if (shinyUnlockFrames && shinyUnlockFrames <= SHINY_SPARKLE_FRAMES && !effects->automaticDisable) {
        const RacedataPlayer &player = Racedata::sInstance->racesScenario.players[effects->playerId];
        if (player.playerType == PLAYER_REAL_LOCAL && (shinyUnlockHuds & (1 << player.hudSlotId))) {
            effects->CreateStarEffect();
            return;
        }
    }
    effects->UpdateStarEffect();
}
kmCall(0x80694d48, UpdateShinySparkles);

}  // namespace Driver
}  // namespace Pulsar
