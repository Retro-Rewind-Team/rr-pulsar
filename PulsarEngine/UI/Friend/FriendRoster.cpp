#include <IO/RRFriend.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <core/nw4r/ut/Misc.hpp>

namespace Pulsar {
namespace RRFriend {

static void *AllocateFriendList() {
    u8 *memory = static_cast<u8 *>(::operator new(listPrefix + maxFriendRoster * sizeof(FriendListEntry)));
    return memory == nullptr ? nullptr : memory + listPrefix;
}
kmCall(0x80622cdc, AllocateFriendList);

static void FreeFriendList(void *list) {
    ::operator delete(static_cast<u8 *>(list) - listPrefix);
}
kmCall(0x805d2084, FreeFriendList);

static bool IsFriendRosterFull(const FriendList &list) {
    const u32 licenseId = RKSYS::Mgr::sInstance->curLicenseId;
    nw4r::ut::AutoMutexLock lock(friendMutex);
    const u32 capacity = GetLoadedRoster(licenseId) != nullptr ? maxFriendRoster : legacyFriendCount;
    const FriendListEntry *entries = reinterpret_cast<const FriendListEntry *>(&list);
    for (u32 i = 0; i < capacity; ++i) {
        if (entries[i].friendCode == 0)
            return false;
    }
    return true;
}
kmBranch(0x805d22c8, IsFriendRosterFull);

static s32 AddFriendToRoster(FriendList &list, const u64 &code) {
    const u32 licenseId = RKSYS::Mgr::sInstance->curLicenseId;
    nw4r::ut::AutoMutexLock lock(friendMutex);
    const u32 capacity = GetLoadedRoster(licenseId) != nullptr ? maxFriendRoster : legacyFriendCount;
    FriendListEntry *entries = reinterpret_cast<FriendListEntry *>(&list);
    for (u32 i = 0; i < capacity; ++i) {
        FriendListEntry &entry = entries[i];
        if (entry.friendCode == 0) {
            entry.friendCode = code;
            entry.friendInfo.AddFriend(i, &code);
            entry.friendStatus = 0;
            return i;
        }
    }
    return -1;
}
kmBranch(0x805d255c, AddFriendToRoster);

static bool LoadFriendEntry(Friend &entry, u32 index) {
    RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    const u32 licenseId = save.curLicenseId;
    if (index < legacyFriendCount)
        return entry.SetFriend(save.licenses[licenseId].friends.friends[index]);

    nw4r::ut::AutoMutexLock lock(friendMutex);
    const Roster *roster = GetLoadedRoster(licenseId);
    if (roster == nullptr)
        return false;
    FriendData data = {};
    memcpy(&data, roster->friends[index], friendDataSize);
    return entry.SetFriend(data);
}
kmWrite32(0x805d2110, 0x7fa4eb78);  // mr r4, r29
kmCall(0x805d2114, LoadFriendEntry);

// The Mii request and its token lookup both scan saved friend entries.
kmWrite32(0x80674358, 0x7f64db78);  // mr r4, r27
kmCall(0x8067435c, LoadFriendEntry);
kmWrite32(0x8067439c, 0x2c1b0000 | maxFriendRoster);
kmWrite32(0x806743e0, 0x48000120);  // Return false when no buddy token is available.
kmWrite32(0x806743e8, 0x48000118);
kmWrite32(0x806748ac, 0x7fe4fb78);  // mr r4, r31
kmCall(0x806748b0, LoadFriendEntry);
kmWrite32(0x806748f0, 0x2c1f0000 | maxFriendRoster);

static void SaveFriendEntry(Friend &entry, u32 index) {
    RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    const u32 licenseId = save.curLicenseId;
    if (index < legacyFriendCount) {
        entry.StoreFriendToDest(save.licenses[licenseId].friends.friends[index]);
    } else {
        nw4r::ut::AutoMutexLock lock(friendMutex);
        if (Roster *roster = GetLoadedRoster(licenseId)) {
            FriendData data;
            entry.StoreFriendToDest(data);
            memcpy(roster->friends[index], &data, friendDataSize);
        }
    }
}
kmWrite32(0x805d221c, 0x7f84e378);  // mr r4, r28
kmCall(0x805d2220, SaveFriendEntry);
kmWrite32(0x805d30c8, 0x7fc4f378);  // mr r4, r30
kmCall(0x805d30cc, SaveFriendEntry);
kmWrite32(0x805d33fc, 0x7f84e378);
kmCall(0x805d3400, SaveFriendEntry);
kmWrite32(0x805d3728, 0x7f84e378);
kmCall(0x805d372c, SaveFriendEntry);

static void InitFriendPage(MiiGroup &miis, u32, u32 presets, EGG::Heap *heap, Pages::FriendList &page) {
    u32 *indexes = reinterpret_cast<u32 *>(reinterpret_cast<u8 *>(&page) + pageIndexesOffset);
    for (u32 i = 0; i < maxFriendRoster; ++i) indexes[i] = i;
    miis.Init(maxFriendRoster, presets, heap);
}
kmWrite32(0x805d47f4, 0x7fc7f378);  // mr r7, r30
kmWrite32(0x805d47f8, 0x38a00004);  // Enable only the 48x48 front-facing preset.
kmCall(0x805d47fc, InitFriendPage);

// Bind the allocated preset both when assigning a friend and when its status changes.
kmWrite32(0x805d39e8, 0x38e00002);
kmWrite32(0x805d3a04, 0x38e00002);
kmWrite32(0x805d3a1c, 0x38e00002);
kmWrite32(0x805d3a34, 0x38e00002);
kmWrite32(0x805d3a4c, 0x38e00002);
kmWrite32(0x805d3eb0, 0x38e00002);
kmWrite32(0x805d3ec8, 0x38e00002);
kmWrite32(0x805d3ee0, 0x38e00002);
kmWrite32(0x805d3ef8, 0x38e00002);
kmWrite32(0x805d3f10, 0x38e00002);

// Native entry counts and checks.
kmWrite32(0x805d1eac, 0x38e00000 | maxFriendRoster);
kmWrite32(0x805d2070, 0x38c00000 | maxFriendRoster);
kmWrite32(0x805d2198, 0x2c1d0000 | maxFriendRoster);
kmWrite32(0x805d222c, 0x2c1c0000 | maxFriendRoster);
kmWrite32(0x805d23d8, 0x38000000 | (maxFriendRoster / 6));
kmWrite32(0x805d24c0, 0x38000000 | (maxFriendRoster / 6));
kmWrite32(0x805d2778, 0x38000000 | (maxFriendRoster / 6));
kmWrite32(0x805d31fc, 0x38000000 | (maxFriendRoster / 6));
kmWrite32(0x805d2708, 0x28040000 | (maxFriendRoster - 1));
kmWrite32(0x805d2874, 0x28040000 | (maxFriendRoster - 1));
kmWrite32(0x805d2890, 0x28040000 | (maxFriendRoster - 1));
kmWrite32(0x805d28c8, 0x28040000 | (maxFriendRoster - 1));
kmWrite32(0x805d2900, 0x28040000 | (maxFriendRoster - 1));
kmWrite32(0x805d2ed0, 0x281f0000 | (maxFriendRoster - 1));
kmWrite32(0x805d2f20, 0x281f0000 | (maxFriendRoster - 1));
kmWrite32(0x805d2d24, 0x2c0f0000 | maxFriendRoster);
kmWrite32(0x805d2dd8, 0x38000000 | (maxFriendRoster / 6));
kmWrite32(0x805d30d8, 0x2c1e0000 | maxFriendRoster);
kmWrite32(0x805d340c, 0x2c1c0000 | maxFriendRoster);
kmWrite32(0x805d366c, 0x2c1c0000 | maxFriendRoster);
kmWrite32(0x805d3738, 0x2c1c0000 | maxFriendRoster);

// Controller offsets relative to the entry array.
kmWrite32(0x805d1ec0, 0x93ff0000 | (codesOffset + 4));
kmWrite32(0x805d1ecc, 0x981f0000 | (codesOffset + 8));
kmWrite32(0x805d1ed4, 0x90bf0000 | codesOffset);
kmWrite32(0x805d2278, 0x88030000 | (codesOffset + 8));
kmWrite32(0x805d2284, 0x85830000 | codesOffset);
kmWrite32(0x805d294c, 0x88030000 | (codesOffset + 8));
kmWrite32(0x805d2968, 0x88030000 | (codesOffset + 8));
kmWrite32(0x805d2978, 0x98030000 | (codesOffset + 8));
kmWrite32(0x805d297c, 0x85830000 | codesOffset);
kmWrite32(0x805d29a4, 0x88030000 | (codesOffset + 8));
kmWrite32(0x805d29b0, 0x85830000 | codesOffset);
kmWrite32(0x805d29c4, 0x981f0000 | (codesOffset + 8));
kmWrite32(0x805d1ed8, 0x93ff0000 | (receiverOffset + 4));
kmWrite32(0x805d1edc, 0x981f0000 | (receiverOffset + 8));
kmWrite32(0x805d1ee0, 0x909f0000 | receiverOffset);
kmWrite32(0x805d2294, 0x881f0000 | (receiverOffset + 8));
kmWrite32(0x805d22a0, 0x819f0000 | receiverOffset);
kmWrite32(0x805d22a4, 0x387f0000 | receiverOffset);
kmWrite32(0x805d2960, 0x88630000 | (receiverOffset + 8));
kmWrite32(0x805d29dc, 0x88030000 | (receiverOffset + 8));
kmWrite32(0x805d29ec, 0x98030000 | (receiverOffset + 8));
kmWrite32(0x805d29f0, 0x85830000 | receiverOffset);
kmWrite32(0x805d2a18, 0x88030000 | (receiverOffset + 8));
kmWrite32(0x805d2a24, 0x85830000 | receiverOffset);
kmWrite32(0x805d2a38, 0x981f0000 | (receiverOffset + 8));

// Sorted indexes, paging and Mii traversal.
kmWrite32(0x80624154, 0x38600000 | (pageIndexesOffset + maxFriendRoster * sizeof(u32)));
kmWrite32(0x805d48ac, 0x387f0000 | pageIndexesOffset);
kmWrite32(0x805d48ec, 0x80840000 | pageIndexesOffset);
kmWrite32(0x805d4a04, 0x809f0000 | (pageIndexesOffset + 5 * sizeof(u32)));
kmWrite32(0x805d4f28, 0x80840000 | pageIndexesOffset);
kmWrite32(0x805d4fd8, 0x80830000 | pageIndexesOffset);
kmWrite32(0x805d5058, 0x80840000 | pageIndexesOffset);
kmWrite32(0x805d536c, 0x80840000 | pageIndexesOffset);
kmWrite32(0x805d48b4, 0x38800000 | maxFriendRoster);
kmWrite32(0x805d48dc, 0x2c1d0000 | maxFriendRoster);
kmWrite32(0x805d4f18, 0x2c1b0000 | maxFriendRoster);
kmWrite32(0x805d4fc0, 0x2c000000 | maxFriendRoster);
kmWrite32(0x805d5048, 0x2c1b0000 | maxFriendRoster);
kmWrite32(0x805d535c, 0x2c1e0000 | maxFriendRoster);
kmWrite32(0x805d54e4, 0x2c1e0000 | maxFriendRoster);

// Status and race-menu reads share the expanded controller array.
kmWrite32(0x805d2b98, 0x88030000 | raceOffset);
kmWrite32(0x805d2c08, 0x88030000 | raceOffset);
kmWrite32(0x805d2c60, 0x88030000 | raceOffset);
kmWrite32(0x805d2cc8, 0x88030000 | raceOffset);
kmWrite32(0x8064de28, 0x80830000 | hostGroupIdOffset);
kmWrite32(0x8064de60, 0x2c1d0000 | maxFriendRoster);

}  // namespace RRFriend
}  // namespace Pulsar
