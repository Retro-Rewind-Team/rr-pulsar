#include <IO/RRFriend.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>

namespace Pulsar {
namespace RRFriend {

static void LoadFriendFile(RKSYS::Mgr &save) {
    save.LoadRKSYS();
    if (save.hasRKSYSLoaded[0])
        CreateFriendFile(*save.rawRKSYS);
}
kmBranch(0x80544848, LoadFriendFile);

static void ReadLicenseRoster(const RKSYS::Binary &raw, RKSYS::LicenseFriends &dest, u32 licenseId) {
    if (!ReadRoster(raw, dest, licenseId))
        RKSYS::LicenseMgr::ReadFriendData(raw, dest, licenseId);
}
kmCall(0x80544dd8, ReadLicenseRoster);

static void WriteLicenseRoster(RKSYS::Binary &raw, const RKSYS::LicenseFriends &src, u32 licenseId) {
    if (!WriteRoster(raw, &src, licenseId)) {
        RKSYS::LicenseMgr::WriteFriendData(raw, src, licenseId);
        return;
    }

    RKSYS::RKPD &license = raw.core.licenses[licenseId];
    memset(license.friends, 0, sizeof(license.friends));
    memset(license.dwcFriends, 0, sizeof(license.dwcFriends));
}
kmCall(0x80546858, WriteLicenseRoster);

static void ClearRosterUponLicenseDeletion(RKSYS::Mgr &save, u32 licenseId) {
    WriteRoster(*save.rawRKSYS, nullptr, licenseId);
    save.EraseLicense(licenseId);
}
kmCall(0x805ee3d8, ClearRosterUponLicenseDeletion);

// Append both token arrays so the profile IDs and pending friend-code pointer keep their stock offsets.
kmWrite32(0x806631b4, 0x38600000 | (tokenSnapshotOffset + friendTokensSize));
kmWrite32(0x80663204, 0x387f0000 | liveTokensOffset);
kmWrite32(0x8066320c, 0x38a00000 | friendTokensSize);
kmWrite32(0x80663214, 0x387f0000 | tokenSnapshotOffset);
kmWrite32(0x8066321c, 0x38a00000 | friendTokensSize);

// FriendMgr::ReadDataFromRKSYS
kmWrite32(0x806633a4, 0x387f0000 | liveTokensOffset);
kmWrite32(0x806633ec, 0x387f0000 | tokenSnapshotOffset);

// FriendMgr::Update creates new tokens at their roster index and refreshes the snapshot.
kmWrite32(0x80663478, 0x3b3f0000 | liveTokensOffset);
kmWrite32(0x806634b4, 0x7efdbb78);  // mr r29, r23
kmWrite32(0x806634b8, 0x4800002c);
kmWrite32(0x806634f4, 0x38630000 | liveTokensOffset);
kmWrite32(0x80663534, 0x28170000 | maxFriendRoster);
kmWrite32(0x8066357c, 0x387f0000 | tokenSnapshotOffset);
kmWrite32(0x80663580, 0x389f0000 | liveTokensOffset);
kmWrite32(0x80663584, 0x38a00000 | friendTokensSize);

// FriendMgr::SetCodesForUnusedIdxs uses the same slot assignment before the network thread is active.
kmWrite32(0x80663684, 0x3b780000 | liveTokensOffset);
kmWrite32(0x806636b8, 0x7f3fcb78);  // mr r31, r25
kmWrite32(0x806636bc, 0x4800002c);
kmWrite32(0x806636f8, 0x38630000 | liveTokensOffset);
kmWrite32(0x80663724, 0x28190000 | maxFriendRoster);

kmWrite32(0x80663770, 0x38630000 | tokenSnapshotOffset);  // IsBuddyFriend
kmWrite32(0x80663824, 0x3bfe0000 | tokenSnapshotOffset);  // GetFriendIdx
kmWrite32(0x80663850, 0x281e0000 | maxFriendRoster);
kmWrite32(0x80663950, 0x3be30000 | liveTokensOffset);  // GetFirstFreeFriendIdx
kmWrite32(0x8066397c, 0x281e0000 | maxFriendRoster);

kmWrite32(0x80656b98, 0x3b9b0000 | liveTokensOffset);  // UpdateFriendsProfile
kmWrite32(0x80656ce8, 0x38840000 | liveTokensOffset);  // UpdateFriendsHasAddedBack
kmWrite32(0x80656d28, 0x38840000 | liveTokensOffset);

// DWC_InitFriendsMatch takes the live array and its full capacity.
kmWrite32(0x80658c0c, 0x38000000 | maxFriendRoster);
kmWrite32(0x80658c28, 0x39450000 | liveTokensOffset);

static void ResetFriendStatuses(RKNet::Controller &controller) {
    memset(controller.friends, 0, sizeof(controller.friends));
    for (u32 i = 0; i < maxFriendRoster; ++i) controller.friends[i].hasAddedBack = true;
}
kmWrite32(0x80655b4c, 0x38600000 | sizeof(RKNet::Controller));
kmWrite32(0x80655f10, 0x7fc3f378);  // mr r3, r30
kmCall(0x80655f14, ResetFriendStatuses);
kmWrite32(0x80655f18, 0x480000b8);  // Skip the original reset loop.
kmBranch(0x80658f80, ResetFriendStatuses);

// Snapshot copies into licenses keep the stock 30-entry RKSYS layout.
kmWrite32(0x805d3398, 0x38840000 | tokenSnapshotOffset);
kmWrite32(0x805d4bd8, 0x38840000 | tokenSnapshotOffset);
kmWrite32(0x805d7718, 0x38840000 | tokenSnapshotOffset);
kmWrite32(0x8061d564, 0x38840000 | tokenSnapshotOffset);
kmWrite32(0x80647254, 0x38840000 | tokenSnapshotOffset);
kmWrite32(0x80647410, 0x38840000 | tokenSnapshotOffset);

// NWC24 reads the snapshot when fetching friend Miis and ghosts.
kmWrite32(0x8066f720, 0x3ba30000 | tokenSnapshotOffset);
kmWrite32(0x806743d8, 0x38830000 | tokenSnapshotOffset);
kmWrite32(0x8067492c, 0x38630000 | tokenSnapshotOffset);

// Controller::UpdateFriendsHasAddedBack
kmWrite32(0x80656cfc, 0x9bdb0000 | hasAddedBackOffset);
kmWrite32(0x80656d38, 0x9bdb0000 | hasAddedBackOffset);
kmWrite32(0x80656d40, 0x9bfb0000 | hasAddedBackOffset);

// Controller::SetFriendDeleted
kmWrite32(0x80656d7c, 0x90830000 | hostGroupIdOffset);
kmWrite32(0x80656d80, 0x98830000 | regionIdOffset);
kmWrite32(0x80656d84, 0x98830000 | statusOffset);
kmWrite32(0x80656d88, 0x98830000 | playerCountOffset);
kmWrite32(0x80656d8c, 0x98830000 | raceOffset);
kmWrite32(0x80656d90, 0x98830000 | dwcStatusOffset);
kmWrite32(0x80656d94, 0x98030000 | hasAddedBackOffset);

kmWrite32(0x806598a4, 0x80630000 | hostGroupIdOffset);  // Join by group ID.

// Controller::GetFriendSearchType
kmWrite32(0x80659fac, 0x88040000 | hasAddedBackOffset);
kmWrite32(0x80659fb8, 0x88040000 | dwcStatusOffset);
kmWrite32(0x80659fcc, 0x88a40000 | statusOffset);
kmWrite32(0x8065a018, 0x88040000 | regionIdOffset);
kmWrite32(0x8065a064, 0x88040000 | regionIdOffset);

// Controller::UpdateStatusData
kmWrite32(0x8065a1d0, 0x38630000 | tokenSnapshotOffset);
kmWrite32(0x8065a1d8, 0x987b0000 | dwcStatusOffset);
kmWrite32(0x8065a1ec, 0x901b0000 | hostGroupIdOffset);
kmWrite32(0x8065a1f4, 0x981b0000 | regionIdOffset);
kmWrite32(0x8065a1fc, 0x981b0000 | statusOffset);
kmWrite32(0x8065a204, 0x981b0000 | playerCountOffset);
kmWrite32(0x8065a20c, 0x981b0000 | raceOffset);
kmWrite32(0x8065a214, 0x93db0000 | hostGroupIdOffset);
kmWrite32(0x8065a218, 0x9bdb0000 | statusOffset);
kmWrite32(0x8065a224, 0x281a0000 | maxFriendRoster);

}  // namespace RRFriend
}  // namespace Pulsar
