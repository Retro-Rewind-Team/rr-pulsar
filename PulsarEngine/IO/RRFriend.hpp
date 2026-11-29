#ifndef _PULSAR_RR_FRIEND_
#define _PULSAR_RR_FRIEND_

#include <core/rvl/DWC/DWCAccount.hpp>
#include <MarioKartWii/RKNet/FriendMgr.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/System/Friend.hpp>
#include <MarioKartWii/UI/FriendList.hpp>
#include <MarioKartWii/UI/Page/Other/FriendList.hpp>

namespace RKSYS {
struct Binary;
struct LicenseFriends;
}  // namespace RKSYS

namespace Pulsar {
class IO;

namespace RRFriend {

const char folder[] = "/RRFriend";
const char path[] = "/RRFriend/RRFriend.pul";
const u32 maxFriendRoster = 120;
const u32 legacyFriendCount = 30;
const u32 licenseCount = 4;

const u32 friendTokensSize = maxFriendRoster * sizeof(DWC::AccFriendData);
const u32 liveTokensOffset = sizeof(RKNet::FriendMgr);
const u32 tokenSnapshotOffset = liveTokensOffset + friendTokensSize;

const u32 friendsOffset = offsetof(RKNet::Controller, friends);
const u32 statusDataOffset = friendsOffset + offsetof(RKNet::Friend, statusData);
const u32 hostGroupIdOffset = statusDataOffset + offsetof(RKNet::StatusData, hostDWCgroupid);
const u32 regionIdOffset = statusDataOffset + offsetof(RKNet::StatusData, regionId);
const u32 statusOffset = statusDataOffset + offsetof(RKNet::StatusData, status);
const u32 playerCountOffset = statusDataOffset + offsetof(RKNet::StatusData, playerCount);
const u32 raceOffset = statusDataOffset + offsetof(RKNet::StatusData, curRace);
const u32 dwcStatusOffset = friendsOffset + offsetof(RKNet::Friend, dwcStatus);
const u32 hasAddedBackOffset = friendsOffset + offsetof(RKNet::Friend, hasAddedBack);

const u32 listPrefix = sizeof(FriendCodesController) + (maxFriendRoster - legacyFriendCount) * sizeof(u64) + sizeof(FriendReceiver);
// Both controllers precede the entries, so the hooks encode these as signed 16-bit displacements.
const u32 codesOffset = 0x10000 - listPrefix;
const u32 receiverOffset = 0x10000 - sizeof(FriendReceiver);
const u32 pageIndexesOffset = sizeof(Pages::FriendList);

struct Roster {
    FriendData friends[maxFriendRoster];
    DWC::AccFriendData dwcFriends[maxFriendRoster];
};
static_assert(sizeof(FriendData) == 0x1c0, "RRFriend.pul friend entry size");
static_assert(sizeof(DWC::AccFriendData) == 0xc, "RRFriend.pul token size");
static_assert(sizeof(Roster) == 0xd7a0, "RRFriend.pul roster size");

void Init(IO &io);
void CreateFriendFile(const RKSYS::Binary &raw);
bool ReadRoster(const RKSYS::Binary &raw, RKSYS::LicenseFriends &dest, u32 licenseId);
bool WriteRoster(const RKSYS::Binary &raw, const RKSYS::LicenseFriends *src, u32 licenseId);
Roster *GetLoadedRoster(u32 licenseId);
void LoadFriendTokens(DWC::AccFriendData *dest, const DWC::AccFriendData *src, u32 size);
void SaveFriendTokens(DWC::AccFriendData *dest, const DWC::AccFriendData *src, u32 size);

}  // namespace RRFriend
}  // namespace Pulsar

#endif
