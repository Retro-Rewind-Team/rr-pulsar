#ifndef _PUL_NETWORK_EXPANSION_
#define _PUL_NETWORK_EXPANSION_

#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/RKNet/SELECT.hpp>
#include <MarioKartWii/RKNet/EVENT.hpp>
#include <MarioKartWii/RKNet/ROOM.hpp>
#include <MarioKartWii/RKNet/ITEM.hpp>
#include <MarioKartWii/RKNet/RACEDATA.hpp>
#include <MarioKartWii/RKNet/RH1.hpp>
#include <MarioKartWii/RKNet/RH2.hpp>
#include <MarioKartWii/RKNet/USER.hpp>
#include <Network/Network.hpp>
#include <Network/FroomCPUs.hpp>

class RacedataScenario;

namespace Pulsar {
namespace Network {

#pragma pack(push, 1)
struct PulPlayerData {  // SELECT struct
    u16 pulCourseVote;  // 0x0 swapped with rank
    u16 sumPoints;  // 0x2
    u8 character;  // 0x4
    u8 kart;  // 0x5
    u8 prevRaceRank;  // 0x6 swapped with coursevote
    u8 starRank;  // 0x8
};
static_assert(sizeof(PulPlayerData) == 0x8, "PulPlayerData size");

struct PulRH1 : public RKNet::RACEHEADER1Packet {
    // Use vanilla padding at 0x25..0x27 without changing any transmitted sizes.
    // The marker distinguishes skin slots from padding sent by older clients.
    void SetCustomCharacterSlots(u8 player1, u8 player2) {
        unknown_0x25[0] = 0x53;
        unknown_0x25[1] = player1;
        unknown_0x25[2] = player2;
    }
    u8 GetCustomCharacterSlot(u32 hudSlotId) const {
        return unknown_0x25[0] == 0x53 && hudSlotId < 2 ? unknown_0x25[1 + hudSlotId] : 0;
    }

    // Pulsar data (always sent)
    u16 pulsarTrackId;  // current
    u8 variantIdx;

    // HAW Vote (always sent)
    u8 chooseNextStatus;
    bool hasTrack;
    u16 nextTrack;  // PulsarId
    u8 transmission[2];

    // These fields are only populated/read when their respective game modes are enabled
    // They are always present in the struct for memory layout, but zeroed when not in use

    // KOStats - only used when PULSAR_MODE_KO is enabled
    u16 timeInDanger;
    u8 almostKOdCounter;
    u8 finalPercentageSum;  // to be divided by racecount at the end of the GP

    // LapKO - only used when PULSAR_MODE_LAPKO is enabled
    u8 lapKoSeq;
    u8 lapKoRoundIndex;
    u8 lapKoActiveCount;
    u8 lapKoElimCount;
    u8 lapKoElims[12];

    // Battle Royale - only used when PULSAR_MODE_BATTLEROYALE is enabled
    // Must stay at the END so we can conditionally expand packet size
    u8 battleRoyaleLossSeq;
    u8 battleRoyaleLossPlayerId;  // 0..11 loss, 0x10 + losing * 12 + gaining means move
    u8 battleRoyaleBalloonCounts;  // low/high nibbles are local player balloon counts, up to two players per aid
    u8 battleRoyaleFinishMask;  // bits are local players with a synced finish time
    u16 battleRoyaleFinishMinutes[2];
    u8 battleRoyaleFinishSeconds[2];
    u16 battleRoyaleFinishMilliseconds[2];

    FroomCPUs::Roster cpuRoster;
};

// Size constants for conditional packet expansion
static const u32 PulRH1BattleRoyaleSize = 14;
static const u32 PulRH1LapKoSize = 16;
static const u32 PulRH1SizeFull = sizeof(PulRH1) - sizeof(FroomCPUs::Roster);
static const u32 PulRH1SizeBase = PulRH1SizeFull - PulRH1LapKoSize - PulRH1BattleRoyaleSize;
static const u32 PulRH1SizeLapKo = PulRH1SizeBase + PulRH1LapKoSize;
static const u32 PulRH1SizeFroomCPUs = sizeof(PulRH1);
static_assert(PulRH1SizeFroomCPUs <= 0xFF, "RH1 section size is one byte");

struct PulRH2 : public RKNet::RACEHEADER2Packet {
    u16 checkpointFinalLapPlayers;
};
struct PulROOM : public RKNet::ROOMPacket {
    // Generic ROOM settings
    u64 hostSystemContext;  // System's context but with just gamemodes taken from the settings
    u32 hostSystemContext2;
    u32 customItemsBitfield;
    u8 raceCount;
    u8 launchRegion;

    // Extended Team settings
    u8 extendedTeams[6];  // 4 bits per PlayerIDX, they encode the team ID (4 * 12 = 48 bits = 6 bytes)

    // Track blocking
    u8 blockedTrackCount;  // Number of valid entries in blockedTracks (up to MAX_TRACK_BLOCKING)
    u8 curBlockingArrayIdx;  // Current write index in circular buffer
    bool lastGroupedTrackPlayed;  // Whether most recent track was a grouped track
    u16 blockedTracks[12];  // PulsarId array (up to MAX_TRACK_BLOCKING tracks)
    u16 customEngineClass;  // 0 when the Custom engine class option is not active
    u8 hostSettingsPreview[HOST_SETTINGS_PREVIEW_COUNT];
    u32 characterRestrictionMask;
    u16 vehicleRestrictionMasks[Restrictions::VEHICLE_WEIGHT_COUNT];

    // Anti-cheat verification tag - proves sender has correct encryption key
    u32 acVerifyTag;
};

enum SELECTComboStatus {
    SELECT_COMBO_DISABLED,
    SELECT_COMBO_ENABLED,
    SELECT_COMBO_SELECTING,
    SELECT_COMBO_SELECTED,
    SELECT_COMBO_WAITING_FOR_START,

    SELECT_COMBO_HOST_START,
};

struct PulSELECT : public RKNet::SELECTPacket {
    u16 pulVote;  // 0x38 no need for 2, they're guaranteed to be the same
    u16 pulWinningTrack;  // 0x3a
    u8 variantIdx;  // 0x3c

    // OTT Settings
    u8 allowChangeComboStatus;

    // KOSettings
    u8 koPerRace;
    u8 racesPerKO;
    bool alwaysFinal;
    bool singleRace1v1Final;
    u8 elimThresholdPlayers;
    u8 elimChangeCount;

    u8 voteVariantIdx[2];

    // Track blocking sync for regional rooms (late joiner support)
    u8 blockedTrackCount;  // Number of valid entries in blockedTracks
    u8 curBlockingArrayIdx;  // Current write index in circular buffer
    bool lastGroupedTrackPlayed;  // Whether most recent track was a grouped track
    u16 reserved;  // Custom character slots: P1 in the high byte, P2 in the low byte
    u16 blockedTracks[12];  // PulsarId array (up to MAX_TRACK_BLOCKING tracks)

    u8 transmission[2];

    // Competitive rooms never use the friend-room CPU roster.
    union {
        FroomCPUs::Roster cpuRoster;
        struct {
            u8 firstRacePoints[12];
            u16 rejoined;
            u32 pids[12];
            u16 ratings[12];
        } compRoster;
    };
    u32 vr;
    u32 br;
    // Competitive mode: the sender's CR and format vote, then the host's decided format and teams (4 bits per aid)
    u16 compRating;
    u8 compVote;
    u8 compFormat;
    u8 compTeams[6];
    u32 compPid;
    u8 compScores[12];
    u8 compRace;
    u16 compDisconnected;

    // Anti-cheat verification tag - proves sender has correct encryption key
    u32 acVerifyTag;  // Must be last encrypted field for alignment
};

static_assert(sizeof(PulSELECT) <= 0xFF, "SELECT section size is one byte");

struct PulRACEDATA : public RKNet::RACEDATAPacket {};
struct PulUSER : public RKNet::USERPacket {};
struct PulITEM : public RKNet::ITEMPacket {};
struct PulEVENT : public RKNet::EVENTPacket {};  // NOT RECOMMENDED as this has variable length
#pragma pack(pop)

static const u32 totalRACESize =
  sizeof(RKNet::RACEPacketHeader) + sizeof(PulRH1) + sizeof(PulRH2) + sizeof(PulSELECT) + 2 * sizeof(PulRACEDATA) + sizeof(PulUSER) + 2 * sizeof(PulITEM) + sizeof(PulEVENT);

class CustomRKNetController {  // Exists to make received packets a pointer array so that the size can be variable
public:
    virtual ~CustomRKNetController();  // 8065741c vtable 808c097c

    u32 unkVtable;  // unknown class vtable 808c0988
    OS::Mutex mutex;  // 0x8

    EGG::Heap *Heap;  // 0x20
    EGG::TaskThread *taskThread;  // 0x24
    RKNet::ConnectionState connectionState;  // 0x28

    RKNet::ErrorParams errorParams;  // 0x2c

    u32 unknown_0x34;

    RKNet::ControllerSub subs[2];  // 0x38
    RKNet::RoomType roomType;  // 0xe8
    u8 unknown_0xec[4];

    RKNet::SplitRACEPointers *splitToSendRACEPackets[2][12];  // 0xf0 split pointers for the outgoing packets, double buffered, indexed by aid
    RKNet::SplitRACEPointers *splitReceivedRACEPackets[2][12];  // 0x150 split pointers for the incoming packets, double buffered, indexed by aid
    RKNet::PacketHolder<void> *fullSendPackets[12];  // 0x1b0 combined outgoing packets, indexed by aid
    u64 lastRACEToSendTimes[12];  // 0x1e0 time when last sent to that aid
    u64 lastRACERecivedTimes[12];  // 0x240 time when last received from that aid
    u64 RACEToSendTimesTaken[12];  // 0x2a0 last send time minus the time of the send before it
    u64 RACEReceivedTimesTaken[12];  // 0x300 last receive time minus the time of the receive before it
    u8 lastRACESendAid;  // 0x360 aid a packet was last sent to

    // MODIFICATIONS
    u8 defaultBuffer[0x25b0 - 0x361];  // 0x361 1 per aid
    u32 toDisconnectAids;  // 0x25b0 for wiimmfi only?
    void *fullPulRecvPackets[12];  // 0x25b4
    // END

    RKNet::StatusData localStatusData;  // 0x25e4 8 bytes, see http://wiki.tockdom.com/wiki/MKWii_Network_Protocol/Server/gpcm.gs.nintendowifi.net#locstring
    u8 originalFriendStorage[0x2754 - 0x25ec];  // 0x25ec
    bool friendsListIsChanged;  // 0x2754 true if unprocessed changes have happeend
    bool shutdownScheduled;  // 0x2755 will cause shutdown of wifi connection on next run of the main loop if true
    bool friendStatusUpdateScheduled;  // 0x2756 if true, the main loop will update all friend statuses on the next iteration
    bool nwc24Related;  // 0x2757
    bool hasprofanity;  // 0x2758 1 if name is bad
    u8 padding2[3];
    s32 badWordsNum;  // 0x275c number of bad strings in the profanity check
    u8 unknown_0x2760[4];
    s32 vr;  // 0x2764
    s32 br;  // 0x2768
    u32 lastSendBufferUsed[12];  // 0x276c last full send buffer used for each aid, 0 or 1
    u32 lastReceivedBufferUsed[12][8];  // 0x279c last Received buffer used for each packet per aid, 1 or 0
    s32 currentSub;  // 0x291c index of the current sub to use, 0 or 1
    u8 aidsBelongingToPlayerIds[12];  // 0x2920 index is player id, value is aid
    u32 disconnectedAids;  // 0x292c 1 if disconnected, index 1 << aid
    u32 disconnectedPlayerIds;  // 0x2930 index 1 << playerId
    u8 unknown_0x2934[0x29c8 - 0x2934];
    RKNet::Friend friends[120];  // 0x29c8
};
size_assert(CustomRKNetController, sizeof(RKNet::Controller));
static_assert(sizeof(_AssertEq<u32, offsetof(CustomRKNetController, localStatusData), offsetof(RKNet::Controller, localStatusData)>), "CustomRKNetController");

static_assert(sizeof(PulROOM) < sizeof(PulSELECT), "ROOM SELECT");

class ExpSELECTHandler {
public:
    static ExpSELECTHandler &Get() {
        return *reinterpret_cast<ExpSELECTHandler *>(RKNet::SELECTHandler::sInstance);
    };
    static void DecideTrack(ExpSELECTHandler &self);

    // Get the vote variant index for a specific player
    u8 GetVoteVariantIdx(u8 aid, u8 hudSlotId) const;

    RKNet::OnlineMode mode;  // from page 0x90 OnInit SectionId Switch
    u32 unknown_0x4;
    PulSELECT toSendPacket;  // 0x8
    PulSELECT *receivedPackets;  // sizeof(PulSELECT) + 0x8

    static const u32 receivedPacketsOffset = (0x8 + sizeof(PulSELECT) + 3) & ~3;
    u8 padding[0x2e0 - (receivedPacketsOffset + sizeof(PulSELECT *))];

    u8 lastSentToAid;  // 0x2e0
    u8 unknown_0x2e4[7];
    u64 lastSentTime;  // 0x2e8
    u64 lastReceivedTimes[12];  // 0x2f0
    u64 unknown_0x350[12];  // 0x350
    u32 unknown_0x3b0[12];  // 0x3b0
    u32 hasNewSELECT;  // 0x3e0 bitflag
    u32 hasNewRACEHEADER_1;  // 0x3e4 bitflag
    u32 aidsWithAccurateRaceSettings;  // 0x3e8
    u32 aidsWithAccurateAidPidMap;  // 0x3ec
    u32 aidsThatHaveVoted;  // 0x3f0
    u8 unknown_0x3F4[4];
};
size_assert(ExpSELECTHandler, sizeof(RKNet::SELECTHandler));
static_assert(sizeof(_AssertEq<u32, offsetof(ExpSELECTHandler, lastSentToAid), offsetof(RKNet::SELECTHandler, lastSentToAid)>), "ExpSELECTHandler");

u8 GetLastRecvSECTIONSize(u8 aid, u8 sectionIdx);
void ImportSpectatorCharacterSlots(const RacedataScenario &scenario);

}  // namespace Network
}  // namespace Pulsar

#endif
