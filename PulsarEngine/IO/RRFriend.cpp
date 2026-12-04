#include <IO/IO.hpp>
#include <IO/RRFriend.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <core/nw4r/ut/Misc.hpp>

namespace Pulsar {
namespace RRFriend {

static const char folder[] = "/RRFriend";
static const char path[] = "/RRFriend/RRFriend.pul";

static IO *friendIO;
OS::Mutex friendMutex;
static Roster *rosterBuffer;
static Roster *licenseRosters[licenseCount];
static bool loaded[licenseCount];

void Init(IO &io) {
    OS::InitMutex(&friendMutex);
    if (io.type == IOType_ISO)
        return;
    rosterBuffer = io.Alloc<Roster>(sizeof(Roster));
    friendIO = &io;
}

static void CreateFriendFile(const RKSYS::Binary &raw) {
    if (friendIO->OpenFile(path, FILE_MODE_READ)) {
        friendIO->Close();
        return;
    }

    if (!friendIO->FolderExists(folder) && !friendIO->CreateFolder(folder))
        return;
    if (!friendIO->CreateAndOpen(path, FILE_MODE_WRITE))
        return;

    for (u32 i = 0; i < licenseCount; ++i) {
        memset(rosterBuffer, 0, sizeof(Roster));
        const RKSYS::RKPD &license = raw.core.licenses[i];
        if (license.magic == 0x524B5044) {
            for (u32 idx = 0; idx < legacyFriendCount; ++idx) memcpy(rosterBuffer->friends[idx], &license.friends[idx], friendDataSize);
            memcpy(rosterBuffer->dwcFriends, license.dwcFriends, sizeof(license.dwcFriends));
        }
        if (friendIO->Write(sizeof(Roster), rosterBuffer) != sizeof(Roster))
            break;
    }
    friendIO->Close();
}

bool ReadRoster(const RKSYS::Binary &raw, RKSYS::LicenseFriends &dest, u32 licenseId) {
    if (friendIO == nullptr)
        return false;
    nw4r::ut::AutoMutexLock lock(friendMutex);
    CreateFriendFile(raw);
    loaded[licenseId] = false;
    if (!friendIO->OpenFile(path, FILE_MODE_READ))
        return false;

    Roster *&saved = licenseRosters[licenseId];
    if (friendIO->GetFileSize() == sizeof(Roster) * licenseCount) {
        if (saved == nullptr)
            saved = friendIO->Alloc<Roster>(sizeof(Roster));
        friendIO->Seek(licenseId * sizeof(Roster));
        loaded[licenseId] = friendIO->Read(sizeof(Roster), saved) == sizeof(Roster);
    }
    friendIO->Close();
    if (!loaded[licenseId])
        return false;

    memset(dest.friends, 0, sizeof(dest.friends));
    for (u32 idx = 0; idx < legacyFriendCount; ++idx) memcpy(&dest.friends[idx], saved->friends[idx], friendDataSize);
    memcpy(dest.dwcFriends, saved->dwcFriends, sizeof(dest.dwcFriends));
    return true;
}

bool WriteRoster(const RKSYS::Binary &raw, const RKSYS::LicenseFriends *src, u32 licenseId) {
    if (friendIO == nullptr)
        return false;
    nw4r::ut::AutoMutexLock lock(friendMutex);
    if (src == nullptr)
        CreateFriendFile(raw);
    if (src != nullptr && !loaded[licenseId])
        return false;
    if (!friendIO->OpenFile(path, FILE_MODE_READ_WRITE))
        return false;

    bool written = false;
    if (friendIO->GetFileSize() == sizeof(Roster) * licenseCount) {
        Roster *saved = licenseRosters[licenseId];
        if (src == nullptr) {
            saved = rosterBuffer;
            memset(saved, 0, sizeof(Roster));
        } else {
            for (u32 idx = 0; idx < legacyFriendCount; ++idx) memcpy(saved->friends[idx], &src->friends[idx], friendDataSize);
            memcpy(saved->dwcFriends, src->dwcFriends, sizeof(src->dwcFriends));
        }

        friendIO->Seek(licenseId * sizeof(Roster));
        written = friendIO->Write(sizeof(Roster), saved) == sizeof(Roster);
        if (written && src == nullptr && loaded[licenseId]) {
            memset(licenseRosters[licenseId], 0, sizeof(Roster));
            loaded[licenseId] = false;
        }
    }
    friendIO->Close();
    return written;
}

Roster *GetLoadedRoster(u32 licenseId) {
    if (!loaded[licenseId])
        return nullptr;
    return licenseRosters[licenseId];
}

static void LoadFriendTokens(DWC::AccFriendData *dest, const DWC::AccFriendData *src, u32 size) {
    const u32 licenseId = RKSYS::Mgr::sInstance->curLicenseId;
    memcpy(dest, src, size);
    const u32 legacyCount = size / sizeof(*src);
    const u32 extraSize = maxFriendRoster * sizeof(*dest) - size;
    if (friendIO != nullptr) {
        nw4r::ut::AutoMutexLock lock(friendMutex);
        if (const Roster *saved = GetLoadedRoster(licenseId)) {
            memcpy(dest + legacyCount, saved->dwcFriends + legacyCount, extraSize);
            return;
        }
    }
    memset(dest + legacyCount, 0, extraSize);
}
kmCall(0x806633e4, LoadFriendTokens);
kmCall(0x8066342c, LoadFriendTokens);

static void SaveFriendTokens(DWC::AccFriendData *dest, const DWC::AccFriendData *src, u32 size) {
    memcpy(dest, src, size);
    const u32 licenseId = RKSYS::Mgr::sInstance->curLicenseId;
    if (friendIO != nullptr) {
        nw4r::ut::AutoMutexLock lock(friendMutex);
        if (Roster *saved = GetLoadedRoster(licenseId)) {
            const u32 legacyCount = size / sizeof(*src);
            memcpy(saved->dwcFriends + legacyCount, src + legacyCount, (maxFriendRoster - legacyCount) * sizeof(*src));
        }
    }
}
kmCall(0x805d339c, SaveFriendTokens);
kmCall(0x805d4bdc, SaveFriendTokens);
kmCall(0x805d771c, SaveFriendTokens);
kmCall(0x8061d568, SaveFriendTokens);
kmCall(0x80647258, SaveFriendTokens);
kmCall(0x80647414, SaveFriendTokens);

}  // namespace RRFriend
}  // namespace Pulsar
