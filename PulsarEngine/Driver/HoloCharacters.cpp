#include <Driver/HoloCharacters.hpp>
#include <IO/Patches.hpp>
#include <IO/RRCharacter.hpp>
#include <Network/Settings/SelectionRestrictions.hpp>
#include <PulsarSystem.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>
#include <MarioKartWii/Audio/RSARPlayer.hpp>
#include <MarioKartWii/System/Random.hpp>
#include <core/egg/DVD/DvdRipper.hpp>
#include <core/nw4r/g3d/res/ResFile.hpp>
#include <core/nw4r/g3d/res/ResTex.hpp>
#include <core/rvl/OS/OSCache.hpp>
#include <include/c_math.h>

namespace Pulsar {
namespace Driver {

static HoloSkin skins[CHARACTER_COUNT][MAX_CUSTOM_CHARACTER_SLOTS + 1];
static HoloColors mainColors;
static HoloColors loaderColors;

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

static float HoloColorWeight(const float rgb[3]) {
    const float maxChannel = rgb[0] > rgb[1] ? (rgb[0] > rgb[2] ? rgb[0] : rgb[2]) : (rgb[1] > rgb[2] ? rgb[1] : rgb[2]);
    const float minChannel = rgb[0] < rgb[1] ? (rgb[0] < rgb[2] ? rgb[0] : rgb[2]) : (rgb[1] < rgb[2] ? rgb[1] : rgb[2]);
    const float chroma = maxChannel - minChannel;
    if (chroma <= 0.0f)
        return 0.0f;
    float hue;
    if (maxChannel == rgb[0]) {
        hue = (rgb[1] - rgb[2]) / chroma;
        if (hue < 0.0f)
            hue += 6.0f;
    } else if (maxChannel == rgb[1]) {
        hue = (rgb[2] - rgb[0]) / chroma + 2.0f;
    } else {
        hue = (rgb[0] - rgb[1]) / chroma + 4.0f;
    }
    hue *= 60.0f;
    const float saturation = chroma / maxChannel;
    const float skin = Smoothstep(0.0f, 12.0f, hue) * (1.0f - Smoothstep(42.0f, 55.0f, hue)) * (1.0f - Smoothstep(0.62f, 0.75f, saturation)) * Smoothstep(0.25f, 0.4f, maxChannel);
    return Smoothstep(0.12f, 0.28f, saturation) * Smoothstep(0.06f, 0.14f, maxChannel) * (1.0f - skin);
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

static u16 ShiftColor(HoloColors &colors, u16 color) {
    u32 &cached = colors.cache[(color ^ color >> 6) & (HOLO_COLOR_CACHE_SIZE - 1)];
    if (cached >> 16 == color)
        return cached & 0xffff;
    float rgb[3];
    UnpackColor(color, rgb);
    const float weight = HoloColorWeight(rgb);
    float lab[3];
    RGBToOklab(rgb, lab);
    const float gold = colors.gold * (1.0f - weight) * Smoothstep(0.18f, 0.35f, lab[0]);
    u16 shifted = color;
    if (weight > 0.001f || gold > 0.001f) {
        const float angle = colors.angle * weight;
        const float cosine = cos(angle);
        const float sine = sin(angle);
        float a = lab[1] * cosine - lab[2] * sine;
        float b = lab[1] * sine + lab[2] * cosine;
        const float goldChroma = 0.10f * Smoothstep(0.18f, 0.6f, lab[0]);
        a += (goldChroma * 0.173648f - a) * gold;
        b += (goldChroma * 0.984808f - b) * gold;
        for (u32 i = 0; i < 12; ++i) {
            OklabToLinear(lab[0], a, b, rgb);
            if (rgb[0] >= -0.002f && rgb[0] <= 1.002f && rgb[1] >= -0.002f && rgb[1] <= 1.002f && rgb[2] >= -0.002f && rgb[2] <= 1.002f)
                break;
            a *= 0.85f;
            b *= 0.85f;
        }
        shifted = PackChannel(rgb[0], 31) << 11 | PackChannel(rgb[1], 63) << 5 | PackChannel(rgb[2], 31);
    }
    cached = static_cast<u32>(color) << 16 | shifted;
    return shifted;
}

static u16 ShiftRGB5A3(HoloColors &colors, u16 texel) {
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

static void ShiftCMPRBlock(HoloColors &colors, u16 *block) {
    u32 &indices = *reinterpret_cast<u32 *>(block + 2);
    const bool opaque = block[0] > block[1];
    u16 first = ShiftColor(colors, block[0]);
    u16 second = ShiftColor(colors, block[1]);
    // CMPR picks 4-colour or 3-colour + transparent mode from the endpoint order, so the order must survive.
    if (opaque ? first < second : first > second) {
        const u16 swap = first;
        first = second;
        second = swap;
        indices ^= opaque ? 0x55555555 : ~indices >> 1 & 0x55555555;
    }
    if (opaque && first == second) {
        if (first != 0)
            --second;
        else
            ++first;
    }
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

static void RecolorTexture(HoloColors &colors, u16 *texels, u32 width, u32 height, u32 format, u32 levels) {
    const u32 count = TexelSize(width, height, format, levels) / 2;
    if (format == GX::GX_TF_CMPR) {
        for (u32 block = 0; block < count; block += 4) ShiftCMPRBlock(colors, texels + block);
    } else if (format == GX::GX_TF_RGB565) {
        for (u32 texel = 0; texel < count; ++texel) texels[texel] = ShiftColor(colors, texels[texel]);
    } else if (format == GX::GX_TF_RGB5A3) {
        for (u32 texel = 0; texel < count; ++texel) texels[texel] = ShiftRGB5A3(colors, texels[texel]);
    }
}

static bool IsHueBetween(float a, float b, float startCos, float startSin, float endCos, float endSin) {
    return startCos * b - startSin * a >= 0.0f && a * endSin - b * endCos >= 0.0f;
}

bool ChooseHoloColors(u32 character, u32 slot, const void *menuModel, EGG::Heap *heap) {
    HoloSkin &skin = skins[character][slot];
    if (skin.shift != 0)
        return true;
    const char *name = ArchiveMgr::GetKartArchivePostfix(static_cast<CharacterId>(character));
    char path[0x80];
    void *model = const_cast<void *>(menuModel);
    if (model == nullptr) {
        snprintf(path, sizeof(path), "/Scene/Model/Driver/%s-%u.brres", name, slot);
        if (IOOverrides::ConvertPathToEntryNumWithLooseOverride(path) < 0)
            return false;
        model = EGG::DvdRipper::LoadToMainRAM(path, nullptr, heap, EGG::DvdRipper::ALLOC_FROM_HEAD, 0, nullptr, nullptr);
        if (model == nullptr)
            return false;
    }

    float penalty[HOLO_HUE_SHIFT_COUNT] = {};
    float shiftCos[HOLO_HUE_SHIFT_COUNT];
    float shiftSin[HOLO_HUE_SHIFT_COUNT];
    for (u32 i = 0; i < HOLO_HUE_SHIFT_COUNT; ++i) {
        shiftCos[i] = cos(HOLO_HUE_SHIFTS[i] * (PI / 180.0f));
        shiftSin[i] = sin(HOLO_HUE_SHIFTS[i] * (PI / 180.0f));
    }
    float total = 0.0f;
    u32 endpoints = 0;
    nw4r::g3d::ResFile file;
    file.data = static_cast<nw4r::g3d::ResFileData *>(model);
    const u32 count = file.GetResTexNumEntries();
    for (u32 i = 0; i < count; ++i) {
        const nw4r::g3d::ResTexData *tex = file.GetResTex(i).data;
        if (tex == nullptr || tex->fmt != GX::GX_TF_CMPR)
            continue;
        const u16 *texels = reinterpret_cast<const u16 *>(reinterpret_cast<const u8 *>(tex) + tex->offsetToTexData);
        const u32 size = TexelSize(tex->width, tex->height, tex->fmt, 1) / 2;
        for (u32 block = 0; block < size; block += 4) {
            for (u32 endpoint = 0; endpoint < 2; ++endpoint) {
                float rgb[3];
                UnpackColor(texels[block + endpoint], rgb);
                const float weight = HoloColorWeight(rgb);
                ++endpoints;
                if (weight <= 0.0f)
                    continue;
                float lab[3];
                RGBToOklab(rgb, lab);
                total += weight;
                for (u32 shift = 0; shift < HOLO_HUE_SHIFT_COUNT; ++shift) {
                    const float a = lab[1] * shiftCos[shift] - lab[2] * shiftSin[shift];
                    const float b = lab[1] * shiftSin[shift] + lab[2] * shiftCos[shift];
                    if (IsHueBetween(a, b, 0.258819f, 0.965926f, -0.573576f, 0.819152f))
                        penalty[shift] += weight * (lab[0] < 0.62f ? 3.0f : 0.3f);
                    else if (IsHueBetween(a, b, 0.766044f, 0.642788f, 0.258819f, 0.965926f))
                        penalty[shift] += weight;
                }
            }
        }
    }
    if (menuModel == nullptr)
        EGG::Heap::free(model, heap);

    u32 roll = 0;
    u8 gold = HOLO_GOLD_AUTO;
    snprintf(path, sizeof(path), "/Scene/Model/Holo/%s-%u.holo", name, slot);
    if (IOOverrides::ConvertPathToEntryNumWithLooseOverride(path) >= 0) {
        u32 size = 0;
        HoloFile *holo = static_cast<HoloFile *>(EGG::DvdRipper::LoadToMainRAM(path, nullptr, heap, EGG::DvdRipper::ALLOC_FROM_HEAD, 0, nullptr, &size));
        if (holo != nullptr && size >= sizeof(HoloFile) && holo->magic == HOLO_FILE_MAGIC) {
            roll = holo->roll;
            gold = holo->gold;
        }
        if (holo != nullptr)
            EGG::Heap::free(holo, heap);
    }

    u32 ranked[HOLO_HUE_SHIFT_COUNT];
    bool used[HOLO_HUE_SHIFT_COUNT] = {};
    for (u32 rank = 0; rank < HOLO_HUE_SHIFT_COUNT; ++rank) {
        u32 next = HOLO_HUE_SHIFT_COUNT;
        for (u32 i = 0; i < HOLO_HUE_SHIFT_COUNT; ++i) {
            if (!used[i] && (next == HOLO_HUE_SHIFT_COUNT || penalty[i] < penalty[next]))
                next = i;
        }
        used[next] = true;
        ranked[rank] = next;
    }
    if (gold == HOLO_GOLD_AUTO)
        skin.gold = static_cast<u8>(255.0f * (1.0f - Smoothstep(0.04f, 0.10f, endpoints != 0 ? total / endpoints : 0.0f)) + 0.5f);
    else
        skin.gold = gold == HOLO_GOLD_ON ? 255 : 0;
    // Both threads read skins, so the shift that marks a skin as chosen is written last.
    skin.shift = ranked[(roll != 0 ? roll - 1 : 0) % HOLO_HUE_SHIFT_COUNT] + 1;
    return true;
}

static bool PrepareHoloColors(HoloColors &colors, u32 character, u32 slot, EGG::Heap *heap) {
    if (character >= CHARACTER_COUNT || slot == 0 || slot > MAX_CUSTOM_CHARACTER_SLOTS || !ChooseHoloColors(character, slot, nullptr, heap))
        return false;
    float shift = HOLO_HUE_SHIFTS[skins[character][slot].shift - 1];
    if (shift > 180.0f)
        shift -= 360.0f;
    const float angle = shift * (PI / 180.0f);
    const float gold = skins[character][slot].gold / 255.0f;
    if (angle != colors.angle || gold != colors.gold) {
        colors.angle = angle;
        colors.gold = gold;
        memset(colors.cache, 0, sizeof(colors.cache));
    }
    return true;
}

void RecolorHoloModel(void *brres, u32 character, u32 slot, EGG::Heap *loaderHeap) {
    HoloColors &colors = loaderHeap != nullptr ? loaderColors : mainColors;
    if (!PrepareHoloColors(colors, character, slot, loaderHeap != nullptr ? loaderHeap : System::sInstance->heap))
        return;
    nw4r::g3d::ResFile file;
    file.data = static_cast<nw4r::g3d::ResFileData *>(brres);
    const u32 count = file.GetResTexNumEntries();
    for (u32 i = 0; i < count; ++i) {
        nw4r::g3d::ResTexData *tex = file.GetResTex(i).data;
        if (tex != nullptr)
            RecolorTexture(colors, reinterpret_cast<u16 *>(reinterpret_cast<u8 *>(tex) + tex->offsetToTexData), tex->width, tex->height, tex->fmt, tex->mipmap_level);
    }
    OS::DCStoreRange(brres, file.data->fileHeader.fileSize);
}

void RecolorHoloIcon(TPLPalette *icon, u32 size, u32 character, u32 slot) {
    if (!PrepareHoloColors(mainColors, character, slot, System::sInstance->heap))
        return;
    // An unbound TPL still holds file offsets where TPLBind later stores pointers.
    u8 *base = reinterpret_cast<u8 *>(icon);
    const TPLDescriptor *descriptors = reinterpret_cast<const TPLDescriptor *>(base + reinterpret_cast<u32>(icon->descriptorArray));
    for (u32 i = 0; i < icon->numDescriptors; ++i) {
        const TPLHeader *header = reinterpret_cast<const TPLHeader *>(base + reinterpret_cast<u32>(descriptors[i].textureHeader));
        RecolorTexture(mainColors, reinterpret_cast<u16 *>(base + reinterpret_cast<u32>(header->data)), header->width, header->height, header->format, header->maxLOD - header->minLOD + 1);
    }
    OS::DCStoreRange(icon, size);
}

void RollHolo(u32 hud, u32 character) {
    if (hud >= 4 || character >= CHARACTER_COUNT || Restrictions::IsCharacterRestrictionConfigActive() || Restrictions::IsVehicleRestrictionConfigActive())
        return;
    const u32 slot = selectedSlots[hud][character];
    if (slot == 0 || (slot & HOLO_SLOT_FLAG) != 0 || RRCharacter::IsHoloUnlocked(character, slot))
        return;
    Random random;
    if (random.NextLimited(HOLO_ODDS) != 0)
        return;
    RRCharacter::UnlockHolo(character, slot);
    selectedSlots[hud][character] = slot | HOLO_SLOT_FLAG;
    Audio::RSARPlayer::PlaySoundById(SOUND_ID_UNLOCKED, 0, 0);
}

}  // namespace Driver
}  // namespace Pulsar
