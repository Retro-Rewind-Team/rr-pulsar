#include <Network/Comp/CompRaceResults.hpp>
#include <Network/Comp/CompTeams.hpp>
#include <Network/Network.hpp>
#include <MarioKartWii/RKNet/PacketMgr.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <core/rvl/DWC/DWCMatch.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <PulsarSystem.hpp>
#include <GlobalFunction.hpp>

namespace Pulsar {
namespace Comp {

int lobbyActive;
bool gpFinished;
u32 rejoinGroupId;
u32 rejoinAttempts;
u32 rejoinRegion;
int matchRatings[CompRating::MODE_COUNT];
bool rejoining;
bool rejoined;
u32 fullFrames;
u32 lobbyGroupId;

bool IsActive() {
    const u32 region = System::sInstance->netMgr.region;
    return region >= Network::REGION_COMP_RETRO && region <= Network::REGION_COMP_VANILLA && IsOnlineConnected();
}

CompRating::Mode GetRatingMode() {
    return static_cast<CompRating::Mode>(System::sInstance->netMgr.region - Network::REGION_COMP_RETRO);
}

bool IsLobbyActive() {
    return lobbyActive && IsActive();
}

static void SuspendMatchmaking(RKNet::Controller *controller) {
    if (IsActive() && !lobbyActive) {
        if (controller->subs[controller->currentSub].playerCount < PLAYER_COUNT) {
            fullFrames = 0;
            return;
        }
        if (++fullFrames < 300)
            return;
    }
    controller->SetVoteMatchmakingSuspend();
}
kmCall(0x80663e64, SuspendMatchmaking);

static void UpdateMatchmaking(RKNet::PacketMgr *packets) {
    packets->UpdateAsRacer();
    if (!IsLobbyActive())
        return;

    RKNet::Controller *controller = RKNet::Controller::sInstance;
    const s32 race = SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber;
    if (Raceinfo::sInstance->stage == RACESTAGE_RACE && !gpFinished && disconnectCount > 0 && disconnectCount < 4 && race < RACE_COUNT - 1)
        controller->SetVoteMatchmakingUnsuspend();
    else
        controller->SetVoteMatchmakingSuspend();
}
kmCall(0x806537f4, UpdateMatchmaking);

static bool IsRoomClosed(u32 pid) {
    if (DWC::GetSuspendMatch())
        return true;
    if (!IsLobbyActive())
        return false;

    for (u8 aid = 0; aid < PLAYER_COUNT; ++aid) {
        const Participant &participant = participants[aid];
        if (participant.valid && participant.disconnected && !participant.rejoined && participant.pid == pid)
            return false;
    }
    return true;
}
kmCall(0x800dea58, IsRoomClosed);

// DWC keeps the requesting profile in r28 and rejects a suspended match at 0x800dea38.
kmWrite32(0x800dea54, 0x7f83e378);
kmWrite32(0x800dea5c, 0x2c030000);
kmWrite32(0x800dea60, 0x41820008);
kmWrite32(0x800dea64, 0x4bffffd4);

// Use friend-room sections for the GP UI while keeping public matchmaking.
SectionId EnterLobby(SectionId id) {
    if (!IsActive())
        return id;
    if (id == SECTION_P1_WIFI_VS)
        return SECTION_P1_WIFI_FRIEND_VS;
    if (id != SECTION_P1_WIFI_VS_VOTING)
        return id;
    if (lobbyActive)
        return SECTION_P1_WIFI_FROOM_VS_VOTING;

    lobbyActive = true;
    fullFrames = 0;
    System::sInstance->netMgr.racesPerGP = RACE_COUNT - 1;
    rejoining = rejoinGroupId != 0;
    rejoined = rejoining;
    rejoinGroupId = 0;

    if (!rejoining) {
        gpFinished = false;
        lastResultsRace = -1;
        disconnectCount = 0;
        localVote = 0;
        format = FORMAT_NONE;
        memset(votes, 0, sizeof(votes));
        memset(teams, 0, sizeof(teams));
        memset(participants, 0, sizeof(participants));
    }
    CompRating::SetPendingPenalty(GetRatingMode(), rejoining ? CompRating::rejoinDisconnectPenalty : CompRating::disconnectPenalty);
    return SECTION_P1_WIFI_FROOM_VS_VOTING;
}

void ApplyDisconnectPenalty() {
    if (!lobbyActive || gpFinished)
        return;

    lobbyActive = false;
    const CompRating::Mode mode = GetRatingMode();
    const u32 cr = CompRating::GetRating(mode);
    const u32 penalty = rejoined ? CompRating::rejoinDisconnectPenalty : CompRating::disconnectPenalty;
    CompRating::SetRating(mode, cr > penalty ? cr - penalty : 0);

    if (!rejoined && SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber < RACE_COUNT - 1) {
        rejoinGroupId = lobbyGroupId;
        rejoinRegion = System::sInstance->netMgr.region;
        rejoinAttempts = 0;
    }
}

static void UpdateLobby() {
    if (!lobbyActive)
        return;

    RKNet::Controller *controller = RKNet::Controller::sInstance;
    if (gpFinished) {
        if (SectionMgr::sInstance->curSection->sectionId != SECTION_P1_WIFI) {
            SectionMgr::sInstance->SetNextSection(SECTION_P1_WIFI, 0);
            return;
        }
        lobbyActive = false;
        if (controller != nullptr)
            controller->ResetRH1andROOM();
        return;
    }

    if (controller == nullptr || controller->roomType == RKNet::ROOMTYPE_NONE || controller->connectionState == RKNet::CONNECTIONSTATE_SHUTDOWN
      || controller->connectionState > RKNet::CONNECTIONSTATE_ROOM) {
        ApplyDisconnectPenalty();
        return;
    }

    const RKNet::ControllerSub &sub = controller->subs[controller->currentSub];
    if (disconnectCount >= 4 && lastResultsRace == SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber) {
        // Losing our own connection also drops every peer.
        for (u8 aid = 0; aid < PLAYER_COUNT; ++aid) {
            if (aid != sub.localAid && participants[aid].valid && !participants[aid].disconnected) {
                FinishGP();
                break;
            }
        }
    }
    if (sub.groupId != 0)
        lobbyGroupId = sub.groupId;
}
static FrameLoadHook menuUpdate(UpdateLobby);
static RaceFrameHook raceUpdate(UpdateLobby);

bool IsRejoinRoom(u32 groupId, u32 hostPid, int started) {
    if (groupId == rejoinGroupId)
        return true;
    if (started == 0)
        return false;
    for (u8 aid = 0; aid < PLAYER_COUNT; ++aid) {
        if (participants[aid].valid && participants[aid].pid == hostPid)
            return true;
    }
    return false;
}

}  // namespace Comp
}  // namespace Pulsar
