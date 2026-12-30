#include <IO/IO.hpp>
#include <IO/Patches.hpp>
#include <IO/RRUnlock.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>
#include <core/nw4r/ut/Misc.hpp>

namespace Pulsar {
namespace RRUnlock {

#ifdef BETA
static const char folder[] = "/RRUnlock";
static const char path[] = "/RRUnlock/RRUnlockBeta.pul";
#else
static const char folder[] = "/RRUnlock";
static const char path[] = "/RRUnlock/RRUnlock.pul";
#endif
static IO *unlockIO;
OS::Mutex mutex;
alignas(32) static Header header;
alignas(32) static Profile profile;
static u32 offset;
static bool dirty;
static ShinyUnlocks pendingRaces[2];

void Init(IO &io) {
    OS::InitMutex(&mutex);
    if (io.type == IOType_ISO)
        return;
    if (!io.FolderExists(folder) && !io.CreateFolder(folder))
        return;
    if (!io.OpenFile(path, FILE_MODE_READ_WRITE) && !io.CreateAndOpen(path, FILE_MODE_READ_WRITE))
        return;
    const s32 size = io.GetFileSize();
    if (size == 0) {
        header.magic = magic;
        header.version = version;
        header.recordSize = sizeof(Profile);
        if (io.Write(sizeof(header), &header) == sizeof(header))
            unlockIO = &io;
    } else if (size >= static_cast<s32>(sizeof(header)) && (size - sizeof(header)) % sizeof(Profile) == 0 && io.Read(sizeof(header), &header) == sizeof(header) && header.magic == magic
      && header.version == version && header.recordSize == sizeof(Profile)) {
        unlockIO = &io;
    }
    io.Close();
    if (!unlockIO)
        memset(&header, 0, sizeof(header));
}

static u32 GetShinyIndex(u32 character, u32 slot) {
    char path[0x80];
    char resolved[IOOverrides::OVERRIDE_MAX_PATH];
    bool redirected;
    snprintf(path, sizeof(path), "/Scene/Model/Driver/%s-%u.brres", ArchiveMgr::GetKartArchivePostfix(static_cast<CharacterId>(character)), slot);
    IOOverrides::ResolveWholeFileOverride(path, resolved, sizeof(resolved), &redirected);
    return redirected ? 1 : 0;
}

bool IsShinyUnlocked(u32 character, u32 slot) {
    if (character >= Driver::CHARACTER_COUNT || slot == 0 || slot > Driver::MAX_CUSTOM_CHARACTER_SLOTS)
        return false;
    const u32 index = GetShinyIndex(character, slot);
    nw4r::ut::AutoMutexLock lock(mutex);
    return (header.shiny[index].slots[character][slot / 8] & (1 << (slot % 8))) != 0;
}

bool TryRollShiny(u32 character, u32 slot) {
    if (character >= Driver::CHARACTER_COUNT || slot == 0 || slot > Driver::MAX_CUSTOM_CHARACTER_SLOTS)
        return false;
    const u32 index = GetShinyIndex(character, slot);
    nw4r::ut::AutoMutexLock lock(mutex);
    u8 &pending = pendingRaces[index].slots[character][slot / 8];
    const u8 mask = 1 << (slot % 8);
    if ((pending | header.shiny[index].slots[character][slot / 8]) & mask)
        return false;
    pending |= mask;
    return true;
}

void FinishShinyRace(u32 character, u32 slot) {
    if (character >= Driver::CHARACTER_COUNT || slot == 0 || slot > Driver::MAX_CUSTOM_CHARACTER_SLOTS)
        return;
    const u32 index = GetShinyIndex(character, slot);
    nw4r::ut::AutoMutexLock lock(mutex);
    pendingRaces[index].slots[character][slot / 8] &= ~(1 << (slot % 8));
}

void UnlockShiny(u32 character, u32 slot) {
    if (character >= Driver::CHARACTER_COUNT || slot == 0 || slot > Driver::MAX_CUSTOM_CHARACTER_SLOTS)
        return;
    const u32 index = GetShinyIndex(character, slot);
    nw4r::ut::AutoMutexLock lock(mutex);
    ShinyUnlocks &shiny = header.shiny[index];
    u8 &bits = shiny.slots[character][slot / 8];
    const u8 mask = 1 << (slot % 8);
    if (bits & mask)
        return;
    bits |= mask;
    if (!unlockIO)
        return;
    if (!unlockIO->OpenFile(path, FILE_MODE_READ_WRITE)) {
        bits &= ~mask;
        return;
    }
    unlockIO->Seek(offsetof(Header, shiny) + index * sizeof(shiny));
    if (unlockIO->Write(sizeof(shiny), &shiny) != sizeof(shiny))
        bits &= ~mask;
    unlockIO->Close();
}

const RaceCount *RecordRace(u32 pid, u32 crc32, u32 id, bool win) {
    if (!unlockIO)
        return nullptr;
    alignas(32) static RaceCount entries[32];
    char file[32];
    snprintf(file, sizeof(file), "%s/%08x.bin", folder, pid);
    if (!unlockIO->OpenFile(file, FILE_MODE_READ_WRITE) && !unlockIO->CreateAndOpen(file, FILE_MODE_READ_WRITE))
        return nullptr;
    const s32 size = unlockIO->GetFileSize();
    if (size < 0 || size % sizeof(RaceCount)) {
        unlockIO->Close();
        return nullptr;
    }
    s32 pos = 0;
    u32 index = 0;
    for (; pos < size; pos += sizeof(RaceCount)) {
        index = (pos % sizeof(entries)) / sizeof(RaceCount);
        if (!index) {
            const u32 remaining = size - pos;
            const u32 bytes = remaining < sizeof(entries) ? remaining : sizeof(entries);
            if (unlockIO->Read(bytes, entries) != bytes) {
                unlockIO->Close();
                return nullptr;
            }
        }
        // Vehicle IDs are 0-35, expanded course IDs start at 0x100.
        if (entries[index].crc32 == crc32 && (crc32 || entries[index].id == id))
            break;
    }
    RaceCount &entry = entries[index];
    if (pos == size) {
        entry.crc32 = crc32;
        entry.races = entry.wins = 0;
    }
    entry.id = id;
    if (entry.races != 0xffffffff)
        ++entry.races;
    if (win && entry.wins != 0xffffffff)
        ++entry.wins;
    unlockIO->Seek(pos);
    const bool saved = unlockIO->Write(sizeof(entry), &entry) == sizeof(entry);
    unlockIO->Close();
    if (!saved)
        return nullptr;
    return &entry;
}

bool Save() {
    dirty = true;
    if (!unlockIO->OpenFile(path, FILE_MODE_READ_WRITE))
        return false;
    unlockIO->Seek(offset);
    dirty = unlockIO->Write(sizeof(profile), &profile) != sizeof(profile);
    unlockIO->Close();
    return !dirty;
}

Profile *Load(u32 pid) {
    if (pid == 0 || unlockIO == nullptr)
        return nullptr;
    if (profile.pid == pid)
        return &profile;
    if ((dirty && !Save()) || !unlockIO->OpenFile(path, FILE_MODE_READ))
        return nullptr;
    const s32 size = unlockIO->GetFileSize();
    if (size < static_cast<s32>(sizeof(header)) || (size - sizeof(header)) % sizeof(profile) != 0) {
        unlockIO->Close();
        return nullptr;
    }
    profile.pid = 0;
    for (offset = sizeof(header); offset < size; offset += sizeof(profile)) {
        alignas(32) u32 prefix[8];
        unlockIO->Seek(offset);
        if (unlockIO->Read(sizeof(prefix), prefix) != sizeof(prefix)) {
            unlockIO->Close();
            return nullptr;
        }
        if (prefix[0] != pid)
            continue;
        unlockIO->Seek(offset);
        const s32 read = unlockIO->Read(sizeof(profile), &profile);
        unlockIO->Close();
        if (read == sizeof(profile))
            return &profile;
        profile.pid = 0;
        return nullptr;
    }
    unlockIO->Close();
    memset(&profile, 0, sizeof(profile));
    profile.pid = pid;
    return &profile;
}

}  // namespace RRUnlock
}  // namespace Pulsar
