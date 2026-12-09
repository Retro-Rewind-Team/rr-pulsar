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
    u32 pid;
    s32 disconnectRace;
    u16 score;
    u16 disconnectPoints;
    u16 firstRaceDisconnectPoints;
    u16 previousTotal;
    u32 cr;
    wchar_t name[11];  // Kept for the team results rows once the player left
};

extern int lobbyActive;  // Also the em_lobby match key, so new players skip started lobbies
extern u8 teams[12];
extern Participant participants[12];

bool IsCompModeActive();
CompRating::Mode GetCompMode();
bool IsCompLobbyActive();
bool IsCompTeamFormat();
bool IsFormatVoteActive();
void CastFormatVote(u8 format);
void OnFormatVoteTimeout();

SectionId SetCompToPrivateLobby(SectionId id);
SectionId MigrateCompHost(SectionId id);

void FillSELECT(Network::PulSELECT &packet);
void ReceiveSELECT(u8 aid, const Network::PulSELECT &packet);
u32 GetPlayerRating(u8 aid);

void OnPrepareRace();
void OnRaceResults(const RacedataScenario &scenario);
void OnPlayerDisconnect(u8 aid);
void ApplyDisconnectPenalty();
u16 GetDisconnectPoints(u8 player);
u16 GetMissingTeamScore(u8 team);
bool HasFinalRatings();
s32 GetRatingChange(u8 aid);
u32 GetNewRating(u8 aid);

void OnMatchmakingSearch();
u32 GetRejoinGroupId();
bool IsRejoinRoom(u32 groupId, u32 hostPid, int started);
bool UseRejoinAttempt();
void ForgetRejoin();

}  // namespace Comp
}  // namespace Pulsar

#endif
