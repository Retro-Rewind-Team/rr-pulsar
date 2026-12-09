#ifndef _PULSAR_COMP_MODE_
#define _PULSAR_COMP_MODE_

#include <kamek.hpp>
#include <MarioKartWii/System/Identifiers.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <Network/Rating/CompRating.hpp>

namespace Pulsar {
namespace Network {
struct PulSELECT;
}
namespace Comp {

static const u32 PLAYER_COUNT = 12;
#ifdef RR_TESTS
static const u32 RACE_COUNT = 4;
#else
static const u32 RACE_COUNT = 12;
#endif
static const char *const matchKeys[CompRating::MODE_COUNT] = {"em_retro", "em_custom", "em_vanilla"};

enum Format {
    FORMAT_FFA,
    FORMAT_2V2,
    FORMAT_3V3,
    FORMAT_4V4,
    FORMAT_6V6,
    FORMAT_COUNT
};
static const u8 FORMAT_NONE = 0xFF;
static const u32 FORMAT_VOTE_SECONDS = 15;

struct Participant {
    bool valid;
    bool disconnected;
    bool present;
    bool rejoined;
    u8 initialAid;
    u32 pid;
    s32 disconnectRace;
    u16 score;
    u16 disconnectPoints;
    u16 firstRaceDisconnectPoints;
    u16 previousTotal;
    u32 cr;
    s32 ratingChange;
    wchar_t name[11];  // Kept for the team results rows once the player left
};

__declspec(weak) int lobbyActive;
__declspec(weak) bool gpFinished;
__declspec(weak) u8 localVote;
__declspec(weak) u8 teams[12];
__declspec(weak) Participant participants[12];
__declspec(weak) u32 rejoinGroupId;
__declspec(weak) u32 rejoinAttempts;

static const u8 playersPerTeam[FORMAT_COUNT] = {1, 2, 3, 4, 6};
static s32 lastResultsRace;
static u32 disconnectCount;
static u8 format;
static u8 votes[12];  // Uses the same encoding as localVote.
static u32 ratings[12];
static u32 pids[12];
static u32 fullFrames;
static u32 lobbyGroupId;
static u32 rejoinRegion;
static bool rejoining;
static bool rejoined;

bool IsCompModeActive();
CompRating::Mode GetCompMode();
bool IsCompLobbyActive();
bool IsCompTeamFormat();
bool IsFormatVoteActive();

SectionId SetCompToPrivateLobby(SectionId id);

void FillSELECT(Network::PulSELECT &packet);
void ReceiveSELECT(u8 aid, const Network::PulSELECT &packet);
u32 GetPlayerRating(u8 aid);

void OnPrepareRace();
void OnRaceResults(const RacedataScenario &scenario);
void OnPlayerDisconnect(u8 aid);
void ApplyDisconnectPenalty();
u16 GetDisconnectPoints(u8 player);
bool GetMissingTeamScore(u8 team, int &score);

void OnMatchmakingSearch();
bool IsRejoinRoom(u32 groupId, u32 hostPid, int started);

}  // namespace Comp
}  // namespace Pulsar

#endif
