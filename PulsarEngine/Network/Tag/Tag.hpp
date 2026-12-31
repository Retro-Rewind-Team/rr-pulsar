#ifndef _PULSAR_TAG_
#define _PULSAR_TAG_

#include <IO/RRUnlock.hpp>

class LayoutUIControl;
namespace Pulsar {
struct ConfigFile;
namespace Tag {

enum Rule {
    CHARACTER_RACES,
    TROPHIES,
    VR,
    CUSTOM_RACES,
    SLOT_RACES,
    CHARACTER_WINS,
    TOTAL_RACES,
    TOTAL_WINS,
    PODIUMS,
    BR,
    CT_TROPHIES,
    RANKING_BADGE,
    ONLINE_TRACK_RACES,
    LOSE_TO_PLAYER,
    STAFF_GHOST,
    VEHICLE_RACES,
    VEHICLE_WINS,
    LICENSE_CODE,
    ONLINE_RACES,
    OFFLINE_RACES,
    HITS_DELIVERED,
    HITS_RECEIVED,
    FAVORITE_CHARACTER,
    ALL_TIMES,
    ALL_GHOSTS,
    BEAT_PLAYER,
    CHARACTER_EVENTS,
    VEHICLE_EVENTS,
    TRACK_TIME,
    BATTLES,
    TRICKS,
    DISTANCE_KM,
    FIRST_DISTANCE_KM,
    WHEEL_EVENTS,
    FAVORITE_VEHICLE,
    RACE_OPPONENTS_BEATEN,
    RACE_OPPONENTS_LOST,
    BATTLE_OPPONENTS_BEATEN,
    BATTLE_OPPONENTS_LOST,
    GP_GOLDS,
    GP_STARS,
    VR_PLACEMENT,
    ITEM_RAIN_RACES,
    OTT_RACES,
    CC200_RACES,
    CT_RACES,
    ROYALE_RACES
};

const u32 modeCount = ROYALE_RACES - ITEM_RAIN_RACES + 1;

struct Definition {
    u32 id;
    u32 threshold;
    u32 color;
    u8 rule;
    u8 character;
    union {
        struct {
            u8 slot;
            u8 mode;
        };
        u16 placement;
    };
    wchar_t text[32];

    bool UsesTrack() const {
        return rule == ONLINE_TRACK_RACES || rule == STAFF_GHOST || rule == TRACK_TIME;
    }
    bool UsesVehicle() const {
        return rule == VEHICLE_RACES || rule == VEHICLE_WINS || rule == FAVORITE_VEHICLE || rule == VEHICLE_EVENTS;
    }
    bool UsesFriendCode() const {
        return rule == LICENSE_CODE || rule == BEAT_PLAYER || rule == LOSE_TO_PLAYER;
    }

    // Track rules use the two character fields for a pack-relative track index.
    u32 TrackIndex() const {
        return (character << 8) | slot;
    }
    u64 FriendCode() const {
        return (static_cast<u64>(character) << 32) | threshold;
    }
};
static_assert(sizeof(Definition) == 80, "Tag config record");

struct Section {
    u32 magic;
    u32 count;
    Definition tags[1];
};

const u32 maxVRRank = 500;
const u16 vrRankCode = 123 << 9;
const u32 miiOutfitCVR = 30000;

struct PendingRace {
    u32 pid;
    u32 character;
    u32 slot;
    u32 kart;
    u32 position;
    u32 track;
    u32 crc32;
    bool modes[modeCount];
    bool offline;
    bool onlineComplete;
    bool matched[RRUnlock::capacity];
};

struct UnlockQueue {
    u32 pid;
    u16 indices[RRUnlock::capacity];
    u16 size;
    u16 saved;
    bool miiOutfitCPending;

    void Pop() {
        --saved;
        --size;
        memmove(indices, indices + 1, size * sizeof(indices[0]));
    }
};

extern u32 count;
extern Definition *tags;
extern Definition *placementTag;
void Load(const ConfigFile &config, u32 size, u32 firstTrack);
void Refresh(u32 rank = 0);
void LoadTimes();
void RecordTime(u32 track);
bool IsMiiOutfitCUnlocked();
bool NextUnlock(const Definition *&tag);
void AcknowledgeUnlock(const Definition *tag);
void FinishRace(u8 playerId, bool eliminated = false);
void FinishOnlineRace();
void CheckRatings(u32 pid, u32 vr, u32 br, u32 rank = 0);
bool IsUnlocked(u32 id);
void Select(u32 id);
const Definition *Selected();
u16 SendTag();
const Definition *ReceiveTag(u16 code, Definition &placement);
bool SetResultTag(LayoutUIControl &control, const Definition *tag);
void ClearColor(LayoutUIControl &control, bool globe = false);
void Show(LayoutUIControl &control, const char *pane, const Definition &tag, const wchar_t *friendCode = nullptr);
}  // namespace Tag
}  // namespace Pulsar

#endif
