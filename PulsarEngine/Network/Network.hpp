#ifndef _PUL_NETWORK_
#define _PUL_NETWORK_

#include <Config.hpp>
#include <IO/RRFriend.hpp>
#include <Network/Settings/SelectionRestrictions.hpp>
#include <Race/CustomItems.hpp>

namespace Pulsar {
namespace Network {

static const u32 MAX_TRACK_BLOCKING = 12;  // Maximum number of blocked tracks synced via packets

static const u32 HOST_SETTINGS_PREVIEW_COUNT = 31;

enum DenyType {
    DENY_TYPE_NORMAL,
    DENY_TYPE_BAD_PACK,
    DENY_TYPE_OTT,
    DENY_TYPE_KICK,
};

enum MatchmakingRegion {
    REGION_RETROS = 0x0A,
    REGION_OTT = 0x0B,
    REGION_200 = 0x0C,
    REGION_ITEMRAIN = 0x0D,
    REGION_BATTLE = 0x0E,
    REGION_BATTLE_ELIM = 0x0F,
    REGION_CTS = 0x14,
    REGION_REGS = 0x15,
    REGION_COMP_RETRO = 0x16,
    REGION_COMP_CUSTOM = 0x17,
    REGION_COMP_VANILLA = 0x18
};

class Mgr {  // Manages network related stuff within Pulsar
public:
    Mgr()
        : racesPerGP(3),
          curBlockingArrayIdx(0),
          lastGroupedTrackPlayed(false),
          region(REGION_RETROS),
          customItemsBitfield(Race::ALL_CUSTOM_ITEMS),
          customEngineClass(150),
          hostCustomEngineClass(0),
          characterRestrictionMask(Restrictions::ALL_CHARACTERS),
          hasHostSettingsPreview(false) {
        for (u32 i = 0; i < Restrictions::VEHICLE_WEIGHT_COUNT; ++i) vehicleRestrictionMasks[i] = Restrictions::ALL_VEHICLES;
    }
    u32 hostContext;
    u32 hostContext2;
    u32 customItemsBitfield;
    DenyType denyType;
    u8 deniesCount;
    u8 ownStatusData;
    u8 statusDatas[RRFriend::maxFriendRoster];
    u8 curBlockingArrayIdx;
    u8 racesPerGP;
    bool lastGroupedTrackPlayed;  // Whether the most recent blocked track was a grouped track
    u8 padding[1];
    u32 region;
    PulsarId *lastTracks;
    u16 customEngineClass;
    u16 hostCustomEngineClass;
    u32 characterRestrictionMask;
    u16 vehicleRestrictionMasks[Restrictions::VEHICLE_WEIGHT_COUNT];
    u8 hostSettingsPreview[HOST_SETTINGS_PREVIEW_COUNT];
    bool hasHostSettingsPreview;
    u8 padding2[2];  // Keep the following System members aligned under packet packing.
};
static_assert(sizeof(Mgr) == 0xc8, "Network manager layout must not depend on packet packing");

}  // namespace Network
}  // namespace Pulsar

#endif
