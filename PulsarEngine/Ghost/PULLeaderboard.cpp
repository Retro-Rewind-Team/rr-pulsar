#include <Ghost/PULLeaderboard.hpp>
#include <Ghost/GhostManager.hpp>
#include <Driver/CustomCharacters.hpp>
#include <Race/CustomCharacters.hpp>
#include <SlotExpansion/UI/ExpansionUIMisc.hpp>
#include <SlotExpansion/CupsConfig.hpp>
#include <runtimeWrite.hpp>

namespace Pulsar {
namespace Ghosts {
typedef int (*FastStaffGhostUnlockFunc)(CourseId courseId);

kmRuntimeUse(0x80550468);
const FastStaffGhostUnlockFunc realIsFastStaffGhostUnlocked = reinterpret_cast<FastStaffGhostUnlockFunc> kmRuntimeAddr(0x80550468);

bool ResolveTrackFromCourseId(CourseId courseId, PulsarId &trackId, CourseId &realCourseId, u8 &variantIdx) {
    trackId = static_cast<PulsarId>(courseId);
    realCourseId = courseId;
    variantIdx = 0;

    const CupsConfig *cupsConfig = CupsConfig::sInstance;
    if (cupsConfig != nullptr) {
        const PulsarId winning = cupsConfig->GetWinning();
        const CourseId winningSlot = cupsConfig->GetCorrectTrackSlot();
        if (courseId == static_cast<CourseId>(winning) || courseId == winningSlot) {
            trackId = winning;
            variantIdx = cupsConfig->GetCurVariantIdx();
            realCourseId = CupsConfig::ConvertTrack_PulsarIdToRealId(winning);
            return true;
        }
    }

    return !CupsConfig::IsReg(trackId);
}

const char Leaderboard::filePathFormat[] = "%s/ldb.pul";
Leaderboard::Leaderboard() {
    memset(this, 0, sizeof(Leaderboard));
    this->magic = Leaderboard::fileMagic;
    this->version = curVersion;
    for (int mode = 0; mode < 4; ++mode) this->hasTrophy[mode] = false;
}

Leaderboard::Leaderboard(const char *folderPath, PulsarId id, bool createNew) {
    char path[IOS::ipcMaxPath];
    snprintf(path, IOS::ipcMaxPath, filePathFormat, folderPath);
    IO *io = IO::sInstance;
    s32 ret = io->OpenFile(path, FILE_MODE_READ_WRITE);
    if (ret)
        ret = io->Read(sizeof(Leaderboard), this);

    const bool isWrongTrack = !CupsConfig::IsReg(id) && this->crc32 != CupsConfig::sInstance->GetCRC32(id);
    if (!ret || isWrongTrack || magic != fileMagic) {
        if (createNew)
            this->CreateFile(id);
        new (this) Leaderboard;
        this->SetTrack(id);
    }
    io->Close();
}

// This is its own function so that the file can be created async
void Leaderboard::CreateFile(PulsarId id) {
    char path[IOS::ipcMaxPath];
    snprintf(path, IOS::ipcMaxPath, filePathFormat, Mgr::folderPath);
    IO *io = IO::sInstance;
    io->CreateAndOpen(path, FILE_MODE_READ_WRITE);
    alignas(0x20) Leaderboard tempCopy;
    tempCopy.SetTrack(id);
    io->Overwrite(sizeof(Leaderboard), &tempCopy);
    io->Close();
};

bool Leaderboard::HasTime(PulsarId id, u8 variant) {
    char folder[IOS::ipcMaxPath];
    char path[IOS::ipcMaxPath];
    CupsConfig::sInstance->GetTrackGhostFolder(folder, id, variant);
    snprintf(path, sizeof(path), filePathFormat, folder);
    IO *io = IO::sInstance;
    if (!io->OpenFile(path, FILE_MODE_READ))
        return false;
    alignas(32) static Leaderboard board;
    const bool valid = io->Read(sizeof(board), &board) == sizeof(board) && board.magic == fileMagic && board.version == curVersion && board.crc32 == CupsConfig::sInstance->GetCRC32(id);
    io->Close();
    if (valid) {
        for (u32 mode = 0; mode < 4; ++mode)
            if (board.entries[mode][ENTRY_1ST].isActive)
                return true;
    }
    return false;
}

void Leaderboard::SetTrack(PulsarId id) {
    if (CupsConfig::IsReg(id))
        return;
    this->crc32 = CupsConfig::sInstance->GetCRC32(id);
    char trackName[0x100];
    UI::GetTrackBMG(trackName, id);
    snprintf(this->name, trackNameLen, "%s", trackName);
}

// Get ldb position
s32 Leaderboard::GetPosition(const Timer &other) const {
    s32 position = -1;
    Timer timer;
    for (int i = ENTRY_10TH; i >= 0; i--) {
        this->EntryToTimer(timer, i);
        if (timer > other)
            position = i;
    }
    return position;
}

s8 Leaderboard::GetRepeatCount(const RKG &rkg) const {
    const TTMode mode = System::sInstance->ttMode;
    const RKGHeader &header = rkg.header;
    s8 repeats = 0;
    for (int i = 0; i < 11; ++i) {
        const PULLdbEntry &cur = this->entries[mode][i];
        if (cur.milliseconds == header.milliseconds && cur.seconds == header.seconds && cur.minutes == header.minutes)
            repeats++;
    }
    return repeats;
}

// updates the ldb with a new entry and a rkg crc32
void Leaderboard::Update(u32 position, const RKSYS::LicenseLdbEntry &entry, u32 rkgCRC32) {
    const TTMode mode = System::sInstance->ttMode;
    if (position != ENTRY_FLAP) {  // if 10 then flap
        for (int i = ENTRY_10TH; i > position; i--) memcpy(&this->entries[mode][i], &this->entries[mode][i - 1], sizeof(PULLdbEntry));
        this->entries[mode][position].rkgCRC32 = rkgCRC32;
    }
    memcpy(&this->entries[mode][position].mii, &entry.miiData, sizeof(RFL::StoreData));
    this->entries[mode][position].minutes = entry.timer.minutes;
    this->entries[mode][position].seconds = entry.timer.seconds;
    this->entries[mode][position].milliseconds = entry.timer.milliseconds;
    this->entries[mode][position].isActive = entry.timer.isActive;
    this->entries[mode][position].controllerType = entry.controllerType;
    this->entries[mode][position].character = entry.character;
    this->entries[mode][position].customCharacterSlot = Race::GetPlayerCustomCharacterSlot(0, entry.character) & ~Driver::SHINY_SLOT_FLAG;
    this->entries[mode][position].kart = entry.kart;
}

// saves and writes to the file
void Leaderboard::Save(const char *folderPath) {
    char path[IOS::ipcMaxPath];
    snprintf(path, IOS::ipcMaxPath, filePathFormat, folderPath);
    IO *file = IO::sInstance;
    file->OpenFile(path, FILE_MODE_WRITE);
    file->Overwrite(sizeof(Leaderboard), this);
    file->Close();
}

void Leaderboard::EntryToTimer(Timer &dest, u8 id) const {
    TTMode mode = System::sInstance->ttMode;
    dest.minutes = this->entries[mode][id].minutes;
    dest.seconds = this->entries[mode][id].seconds;
    dest.milliseconds = this->entries[mode][id].milliseconds;
    dest.isActive = this->entries[mode][id].isActive;
}

void Leaderboard::EntryToGameEntry(RKSYS::LicenseLdbEntry &dest, u8 id) const {
    this->EntryToTimer(dest.timer, id);
    TTMode mode = System::sInstance->ttMode;
    memcpy(&dest.miiData, &this->entries[mode][id].mii, sizeof(RFL::StoreData));
    dest.character = this->entries[mode][id].character;
    dest.kart = this->entries[mode][id].kart;
    dest.controllerType = this->entries[mode][id].controllerType;
}

// PULEntry to LicenseLdbEntry
const RKSYS::LicenseLdbEntry *Leaderboard::GetEntry(u32 index) {
    Mgr *manager = Mgr::sInstance;
    manager->GetLeaderboard().EntryToGameEntry(manager->entry, index);
    return &manager->entry;
}
kmWrite32(0x8085d5bc, 0x3860000a);
kmCall(0x8085d5c8, Leaderboard::GetEntry);
kmWrite32(0x8085d784, 0x3860000b);
kmWrite32(0x8085d8c8, 0x5743063E);
kmCall(0x8085d8d0, Leaderboard::GetEntry);  // actual leaderboard
kmWrite32(0x8085da14, 0x281a000a);
kmWrite32(0x8085da2c, 0x83230028);
kmWrite32(0x8085da4c, 0x3860000a);
kmCall(0x8085da54, Leaderboard::GetEntry);

// Correct BMG if you beat the expert
kmWrite32(0x8085d744, 0x38805000);
int Leaderboard::ExpertBMGDisplay(CourseId courseId) {
    PulsarId trackId;
    CourseId realCourseId;
    u8 variantIdx;
    const bool hasPulsarTrack = ResolveTrackFromCourseId(courseId, trackId, realCourseId, variantIdx);
    if (!hasPulsarTrack || CupsConfig::IsReg(trackId)) {
        return realIsFastStaffGhostUnlocked(realCourseId);
    }

    if (System::sInstance == nullptr || System::sInstance->heap == nullptr)
        return 1;

    Mgr *manager = Mgr::sInstance;
    if (manager == nullptr) {
        manager = new (System::sInstance->heap, 0x20) Mgr;
        Mgr::sInstance = manager;
    }

    if (manager->pulsarId != trackId || manager->variantIdx != variantIdx || manager->files == nullptr) {
        manager->Init(trackId, variantIdx);
    }

    Timer bestTime;
    manager->GetLeaderboard().EntryToTimer(bestTime, ENTRY_1ST);
    const Timer &expert = manager->GetExpert();
    if (expert.isActive && bestTime.isActive && expert > bestTime)
        return 2;
    return 1;
}
kmCall(0x805e2360, Leaderboard::ExpertBMGDisplay);
kmCall(0x805e237c, Leaderboard::ExpertBMGDisplay);
kmCall(0x80613758, Leaderboard::ExpertBMGDisplay);
kmCall(0x80617ef8, Leaderboard::ExpertBMGDisplay);
kmCall(0x80618e28, Leaderboard::ExpertBMGDisplay);
kmCall(0x8085d60c, Leaderboard::ExpertBMGDisplay);
kmCall(0x8085dc0c, Leaderboard::ExpertBMGDisplay);
kmWrite32(0x8085dc10, 0x38000002);

void Leaderboard::SetFavGhost(u32 fileIdx, TTMode mode, bool add) {
    char *dest = &this->favGhost[mode][0];
    dest[0] = '\0';
    if (add)
        strncpy(dest, Mgr::GetGhostFileName(fileIdx), IOS::ipcMaxFileName);
}
}  // namespace Ghosts
}  // namespace Pulsar
