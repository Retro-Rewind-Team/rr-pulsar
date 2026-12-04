#ifndef _PULSAR_RR_FRIEND_
#define _PULSAR_RR_FRIEND_

#include <core/rvl/DWC/DWCAccount.hpp>
#include <core/rvl/OS/OSMutex.hpp>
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

// Keep the friend identity, stats and Mii. The rest of the stock entry is for Time Trial records.
const u32 friendDataSize = offsetof(FriendData, unknown_0x70);
struct Roster {
    u8 friends[maxFriendRoster][friendDataSize];
    DWC::AccFriendData dwcFriends[maxFriendRoster];
};
static_assert(sizeof(Roster) == 0x3a20, "RRFriend.pul roster size");

extern OS::Mutex friendMutex;

void Init(IO &io);
bool ReadRoster(const RKSYS::Binary &raw, RKSYS::LicenseFriends &dest, u32 licenseId);
bool WriteRoster(const RKSYS::Binary &raw, const RKSYS::LicenseFriends *src, u32 licenseId);
Roster *GetLoadedRoster(u32 licenseId);
// Copies the first size bytes of src into a license and the rest into its loaded roster.
void SaveFriendTokens(DWC::AccFriendData *dest, const DWC::AccFriendData *src, u32 size);

}  // namespace RRFriend
}  // namespace Pulsar

#endif
