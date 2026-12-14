#include <IO/IO.hpp>
#include <IO/Patches.hpp>
#include <IO/RRCharacter.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>

namespace Pulsar {
namespace RRCharacter {

static const char folder[] = "/RRCharacter";
static const char *const paths[2] = {"/RRCharacter/RRCharacter.pul", "/RRCharacter/RRCharacterPatches.pul"};

static IO *characterIO;
alignas(0x20) static File files[2];
static bool loaded[2];

void Init(IO &io) {
    if (io.type != IOType_ISO)
        characterIO = &io;
}

static u32 GetSkinFile(u32 character, u32 slot) {
    char path[0x80];
    char resolved[IOOverrides::OVERRIDE_MAX_PATH];
    bool redirected;
    snprintf(path, sizeof(path), "/Scene/Model/Driver/%s-%u.brres", ArchiveMgr::GetKartArchivePostfix(static_cast<CharacterId>(character)), slot);
    IOOverrides::ResolveWholeFileOverride(path, resolved, sizeof(resolved), &redirected);
    return redirected ? 1 : 0;
}

static File &LoadCharacterFile(u32 index) {
    File &file = files[index];
    if (loaded[index])
        return file;
    loaded[index] = true;
    if (characterIO != nullptr && characterIO->OpenFile(paths[index], FILE_MODE_READ)) {
        const s32 length = characterIO->Read(sizeof(file), &file);
        characterIO->Close();
        if (length == sizeof(file) && file.magic == magic && file.version == version)
            return file;
    }
    memset(&file, 0, sizeof(file));
    file.magic = magic;
    file.version = version;
    return file;
}

bool IsHoloUnlocked(u32 character, u32 slot) {
    if (character >= Driver::CHARACTER_COUNT || slot == 0 || slot > Driver::MAX_CUSTOM_CHARACTER_SLOTS)
        return false;
    const File &file = LoadCharacterFile(GetSkinFile(character, slot));
    return (file.holoUnlocks[character][slot / 8] & (1 << (slot % 8))) != 0;
}

void UnlockHolo(u32 character, u32 slot) {
    if (IsHoloUnlocked(character, slot) || character >= Driver::CHARACTER_COUNT || slot == 0 || slot > Driver::MAX_CUSTOM_CHARACTER_SLOTS)
        return;
    const u32 index = GetSkinFile(character, slot);
    File &file = files[index];
    file.holoUnlocks[character][slot / 8] |= 1 << (slot % 8);
    if (characterIO == nullptr)
        return;
    if (!characterIO->FolderExists(folder) && !characterIO->CreateFolder(folder))
        return;
    if (!characterIO->CreateAndOpen(paths[index], FILE_MODE_WRITE))
        return;
    characterIO->Write(sizeof(file), &file);
    characterIO->Close();
}

}  // namespace RRCharacter
}  // namespace Pulsar
