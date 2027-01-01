#include <Driver/CustomCharacters.hpp>
#include <Driver/ShinyCharacters.hpp>
#include <IO/Patches.hpp>
#include <Race/CustomCharacters.hpp>
#include <Network/FroomCPUs.hpp>
#include <Settings/Settings.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>
#include <MarioKartWii/3D/Model/ModelDirector.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/Scene/GameScene.hpp>
#include <MarioKartWii/UI/Ctrl/CtrlRace/CtrlRace2DMap.hpp>
#include <core/egg/DVD/DvdRipper.hpp>
#include <MarioKartWii/System/Random.hpp>
#include <core/rvl/dvd/dvd.hpp>
#include <core/rvl/tpl.hpp>

namespace Pulsar {
namespace Race {

u8 racePlayerSlots[12];
u32 GetPlayerCustomCharacterSlot(u32 playerId, CharacterId character, bool isAward) {
    const u32 characterId = static_cast<u32>(character);
    if (characterId >= Driver::CHARACTER_COUNT)
        return 0;
    // Menu callers use 12 + the local HUD slot to bypass race player IDs.
    if (playerId >= 12 || Racedata::sInstance == nullptr)
        return Driver::selectedSlots[playerId >= 12 ? playerId - 12 : 0][characterId];
    const RacedataScenario &scenario = isAward ? Racedata::sInstance->awardScenario : Racedata::sInstance->racesScenario;
    if (playerId >= scenario.playerCount || scenario.players[playerId].characterId != character)
        return Driver::selectedSlots[0][characterId];
    const RacedataPlayer &player = scenario.players[playerId];
    if (player.playerType == PLAYER_GHOST) {
        const u8 offset = Racedata::sInstance->racesScenario.players[0].playerType != PLAYER_GHOST ? 1 : 0;
        const int rkgIndex = static_cast<int>(playerId) - offset;
        const u32 slot = Racedata::sInstance->ghosts[rkgIndex].header.unknown_6;
        return slot <= Driver::MAX_CUSTOM_CHARACTER_SLOTS && Driver::characterTables[characterId][slot] ? slot : 0;
    }
    if (player.playerType != PLAYER_REAL_LOCAL && (scenario.localPlayerCount > 1 || Settings::Mgr::Get().GetSettingValue(Settings::SETTING_DISPLAYCUSTOMSKINS) == DISPLAYCUSTOMSKINS_DISABLED))
        return 0;
    const u32 slot = racePlayerSlots[playerId];
    const u32 base = slot & ~Driver::SHINY_SLOT_FLAG;
    return base <= Driver::MAX_CUSTOM_CHARACTER_SLOTS && Driver::characterTables[characterId][base] ? slot : 0;
}

void RandomizeCPUCharacterTables(const RacedataScenario &scenario) {
    Random random;
    const GameMode mode = scenario.settings.gamemode;
    for (u32 player = 0; player < scenario.playerCount; ++player) {
        const RacedataPlayer &entry = scenario.players[player];
        const u32 character = static_cast<u32>(entry.characterId);
        if (character >= Driver::CHARACTER_COUNT)
            continue;
        if (entry.playerType == PLAYER_REAL_ONLINE)
            continue;
        if (entry.playerType != PLAYER_CPU) {
            if (entry.playerType == PLAYER_REAL_LOCAL && scenario.settings.gametype != GAMETYPE_REPLAY && (mode == MODE_GRAND_PRIX || mode == MODE_VS_RACE || mode == MODE_BATTLE))
                Driver::RollShiny(entry.hudSlotId, character);
            racePlayerSlots[player] = entry.playerType == PLAYER_REAL_LOCAL ? Driver::selectedSlots[entry.hudSlotId][character] : 0;
            continue;
        }
        if (FroomCPUs::IsCPU(player)) {
            racePlayerSlots[player] = FroomCPUs::roster.entries[FroomCPUs::playerSlots[player]].characterSlot;
            continue;
        }
        if (scenario.settings.raceNumber != 0)
            continue;
        racePlayerSlots[player] = 0;

        u32 slotCount = 0;
        for (u32 slot = 0; slot <= Driver::MAX_CUSTOM_CHARACTER_SLOTS; ++slot) {
            if (Driver::characterTables[character][slot])
                ++slotCount;
        }
        if (slotCount == 0)
            continue;
        u32 selected = random.NextLimited(slotCount);
        for (u32 slot = 0; slot <= Driver::MAX_CUSTOM_CHARACTER_SLOTS; ++slot) {
            if (!Driver::characterTables[character][slot])
                continue;
            if (selected == 0) {
                racePlayerSlots[player] = slot;
                break;
            }
            --selected;
        }
    }
}

static s32 LoadCustomCharactersForPlayer(char *path, u32 size, const char *format, const char *vehicleName, const char *teamSuffix, const char *characterName, const char *modeSuffix, u32 playerId) {
    u32 character = 0;
    while (character < Driver::CHARACTER_COUNT && strcmp(characterName, ArchiveMgr::GetKartArchivePostfix(static_cast<CharacterId>(character))) != 0) {
        ++character;
    }
    const u32 slot = character < Driver::CHARACTER_COUNT ? GetPlayerCustomCharacterSlot(playerId, static_cast<CharacterId>(character)) & ~Driver::SHINY_SLOT_FLAG : 0;
    if (slot != 0) {
        char archivePath[0x80];
        snprintf(archivePath, sizeof(archivePath), "/Race/Kart/%s%s-%s-%u%s.szs", vehicleName, teamSuffix, characterName, slot, modeSuffix);
        if (IOOverrides::ConvertPathToEntryNumWithLooseOverride(archivePath) >= 0)
            return snprintf(path, size, "Race/Kart/%s%s-%s-%u%s", vehicleName, teamSuffix, characterName, slot, modeSuffix);
    }
    return snprintf(path, size, format, vehicleName, teamSuffix, characterName, modeSuffix);
}

static s32 LoadCustomCharacters(char *path, u32 size, const char *format, const char *vehicleName, const char *teamSuffix, const char *characterName, const char *modeSuffix) {
    return LoadCustomCharactersForPlayer(path, size, format, vehicleName, teamSuffix, characterName, modeSuffix, 12);
}
kmCall(0x80540d9c, LoadCustomCharacters);

static s32 LoadCustomCharactersForRacePlayer(char *path, u32 size, const char *format, const char *vehicleName, const char *teamSuffix, const char *characterName, const char *modeSuffix) {
    register u32 resourceManager;
    register u32 archive;
    asm(mr resourceManager, r30;);
    asm(mr archive, r31;);
    const u32 playerId = (archive - resourceManager - 8) / 0x1c;
    return LoadCustomCharactersForPlayer(path, size, format, vehicleName, teamSuffix, characterName, modeSuffix, playerId);
}
kmCall(0x80540ef4, LoadCustomCharactersForRacePlayer);

static s32 LoadCustomCharactersForRacePlayerHolder2(char *path, u32 size, const char *format, const char *vehicleName, const char *teamSuffix, const char *characterName, const char *modeSuffix) {
    register u32 resourceManager;
    register u32 archive;
    asm(mr resourceManager, r30;);
    asm(mr archive, r31;);
    const u32 playerId = (archive - resourceManager - 0x158) / 0x1c;
    return LoadCustomCharactersForPlayer(path, size, format, vehicleName, teamSuffix, characterName, modeSuffix, playerId);
}
kmCall(0x80541048, LoadCustomCharactersForRacePlayerHolder2);

static void *CopyShinyRaceModel(void *model, u8 player, const char *name) {
    if (model == nullptr || player >= 12)
        return model;
    const CharacterId character = Racedata::sInstance->racesScenario.players[player].characterId;
    const u32 skin = GetPlayerCustomCharacterSlot(player, character);
    if ((skin & Driver::SHINY_SLOT_FLAG) == 0)
        return model;
    // Race kart archives stay mounted across races and restarts, so never recolor the archive's own file.
    const u32 size = static_cast<g3d::ResFileData *>(model)->fileHeader.fileSize;
    void *copy = EGG::Heap::alloc(size, 0x20, ScnMgr::sInstance[0]->curHeap);
    if (copy == nullptr)
        return model;
    memcpy(copy, model, size);
    Driver::RecolorShinyModel(copy, character, skin & ~Driver::SHINY_SLOT_FLAG, nullptr, strcmp(name, "driver_model.brres") == 0);
    return copy;
}

static void *LoadRaceKartModel(const ArchiveMgr *manager, u8 player, const char *name, u32 *size) {
    return CopyShinyRaceModel(manager->GetKartArchiveFile(player, name, size), player, name);
}
kmCall(0x80576dc8, LoadRaceKartModel);
kmCall(0x80576ecc, LoadRaceKartModel);

static void *LoadRaceKartModelHolder2(const ArchiveMgr *manager, u8 player, const char *name, u32 *size) {
    return CopyShinyRaceModel(manager->GetKartArchiveFileHolder2(player, name, size), player, name);
}
kmCall(0x80576e2c, LoadRaceKartModelHolder2);

static void BindAwardCharacterBRRES(g3d::ResFile &file, ArchiveSource source, const char *name) {
    register const CharacterId *character;
    register const Mii *mii;
    asm(mr character, r23;);
    asm(mr mii, r17;);
    if (static_cast<u32>(*character) < Driver::CHARACTER_COUNT) {
        const RacedataScenario &scenario = Racedata::sInstance->awardScenario;
        for (u32 player = 0; player < 12; ++player) {
            if (scenario.players[player].playerType == PLAYER_NONE || scenario.players[player].characterId != *character)
                continue;
            // Award models use spare character IDs for duplicates; r17 identifies their original player.
            if (mii != nullptr && mii != &scenario.players[player].mii)
                continue;
            const u32 skin = GetPlayerCustomCharacterSlot(player, *character, true);
            const u32 slot = skin & ~Driver::SHINY_SLOT_FLAG;
            if (slot != 0) {
                char path[0x80];
                snprintf(path, sizeof(path), "/Scene/Model/Driver/%s-%u.brres", ArchiveMgr::GetKartArchivePostfix(*character), slot);
                if (IOOverrides::ConvertPathToEntryNumWithLooseOverride(path) >= 0) {
                    ModelDirector::RipAndBindBRRES(file, path, static_cast<EGG::ExpHeap *>(ScnMgr::sInstance[0]->curHeap), true);
                    if (skin != slot)
                        Driver::RecolorShinyModel(file.data, *character, slot);
                    return;
                }
            }
            break;
        }
    }
    ModelDirector::BindBRRES(file, source, name);
}
kmCall(0x80789728, BindAwardCharacterBRRES);

static bool LinkCustomAwardAnimations(ModelDirector *model, g3d::ResFile &file) {
    if (file.GetResAnmChr("sel_wait").data == nullptr)
        return false;
    for (u32 id = 0; id < 6; ++id) {
        const AnmType type = id % 3 == 0 ? ANMTYPE_CHR : id % 3 == 1 ? ANMTYPE_TEXPAT : ANMTYPE_TEXSRT;
        const bool exists =
          type == ANMTYPE_CHR || (type == ANMTYPE_TEXPAT && file.GetResAnmTexPat("sel_wait").data != nullptr) || (type == ANMTYPE_TEXSRT && file.GetResAnmTexSrt("sel_wait").data != nullptr);
        if (exists)
            model->LinkAnimation(id, file, "sel_wait", type, false, nullptr, ARCHIVE_HOLDER_KART, 0);
        else
            model->LinkEmptyAnm(id);
    }
    return true;
}

// Replace the six award animation bindings only for driver BRRES files containing sel_wait.
extern "C" g3d::ResAnmChr GetResAnmChr__Q34nw4r3g3d7ResFileCFPCc(const g3d::ResFile *file, const char *name);
static asmFunc LinkAwardAnimations() {
    ASM(
        nofralloc;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        stw r3, 0x8(r1);
        stw r4, 0xc(r1);
        mr r4, r3;
        mr r3, r15;
        bl LinkCustomAwardAnimations;
        cmpwi r3, 0;
        beq original;
        lwz r12, 0x24(r1);
        addi r12, r12, 0x23c;
        mtlr r12;
        addi r1, r1, 0x20;
        blr;
    original:
        lwz r3, 0x8(r1);
        lwz r4, 0xc(r1);
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        b GetResAnmChr__Q34nw4r3g3d7ResFileCFPCc;
    )
}
kmCall(0x807897e0, LinkAwardAnimations);

static bool IsValidCharacterIcon(const TPLPalette *icon, u32 size) {
    if (size < sizeof(TPLPalette) || icon->versionNumber != 0x0020af30 || icon->numDescriptors == 0)
        return false;
    const u8 *data = reinterpret_cast<const u8 *>(icon);
    const u32 offset = reinterpret_cast<u32>(icon->descriptorArray);
    if (offset < sizeof(TPLPalette) || offset > size || icon->numDescriptors > (size - offset) / sizeof(TPLDescriptor))
        return false;
    const TPLDescriptor *descriptors = reinterpret_cast<const TPLDescriptor *>(data + offset);
    for (u32 i = 0; i < icon->numDescriptors; ++i) {
        const u32 texture = reinterpret_cast<u32>(descriptors[i].textureHeader);
        const u32 palette = reinterpret_cast<u32>(descriptors[i].CLUTHeader);
        if (texture == 0 && i == 0)
            return false;
        if (texture != 0) {
            if (texture > size || size - texture < sizeof(TPLHeader))
                return false;
            const TPLHeader *header = reinterpret_cast<const TPLHeader *>(data + texture);
            if (header->unpacked || reinterpret_cast<u32>(header->data) >= size)
                return false;
        }
        if (palette != 0) {
            if (palette > size || size - palette < sizeof(TPLClutHeader))
                return false;
            const TPLClutHeader *header = reinterpret_cast<const TPLClutHeader *>(data + palette);
            if (header->unpacked || reinterpret_cast<u32>(header->data) >= size)
                return false;
        }
    }
    return true;
}

void LoadCustomCharacterIcon(CharacterId character, u32 skin, nw4r::lyt::Pane *pane, nw4r::lyt::Pane *shadow0, nw4r::lyt::Pane *shadow1, bool minimap) {
    const u32 slot = skin & ~Driver::SHINY_SLOT_FLAG;
    if (static_cast<u32>(character) >= Driver::CHARACTER_COUNT || slot == 0)
        return;

    char path[0x80];
    if (minimap)
        snprintf(path, sizeof(path), "/Race/Map/%s-%u.tpl", ArchiveMgr::GetKartArchivePostfix(character), slot);
    else
        snprintf(path, sizeof(path), "/Race/Portrait/%s-%u-css.tpl", ArchiveMgr::GetKartArchivePostfix(character), slot);
    if (IOOverrides::ConvertPathToEntryNumWithLooseOverride(path) < 0)
        return;

    // Result controls initialize after GameScene locks its dynamic heaps.
    EGG::Heap *heap = GameScene::GetCurrent()->structsHeaps.heaps[0];
    const u16 heapFlags = heap->dameFlag;
    heap->dameFlag &= ~1;
    u32 size = 0;
    TPLPalettePtr icon = static_cast<TPLPalettePtr>(EGG::DvdRipper::LoadToMainRAM(path, nullptr, heap, EGG::DvdRipper::ALLOC_FROM_HEAD, 0, nullptr, &size));
    heap->dameFlag = heapFlags;
    if (icon == nullptr)
        return;

    // TPLBind relocates every descriptor in place without checking the file size.
    if (!IsValidCharacterIcon(icon, size)) {
        heap->free(icon);
        return;
    }
    pane->GetMaterial()->GetTexMapAry()->ReplaceImage(icon);
    if (shadow0 != nullptr)
        shadow0->GetMaterial()->GetTexMapAry()->ReplaceImage(icon);
    if (shadow1 != nullptr)
        shadow1->GetMaterial()->GetTexMapAry()->ReplaceImage(icon);
}

}  // namespace Race
}  // namespace Pulsar
