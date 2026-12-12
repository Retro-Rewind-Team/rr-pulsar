#ifndef _PULSAR_COMP_LOBBY_
#define _PULSAR_COMP_LOBBY_

#include <IO/RRComp.hpp>
#include <MarioKartWii/System/Identifiers.hpp>

namespace Pulsar {
namespace Comp {

static const u32 PLAYER_COUNT = 12;
#ifdef RR_TESTS
static const s32 RACE_COUNT = 4;
#else
static const s32 RACE_COUNT = 12;
#endif
static const char *const matchKeys[CompRating::MODE_COUNT] = {"em_retro", "em_custom", "em_vanilla"};

extern int lobbyActive;
extern bool gpFinished;
extern bool rejoining;
extern bool rejoined;
extern u32 fullFrames;
extern u32 lobbyGroupId;
extern u32 rejoinGroupId;
extern u32 rejoinAttempts;
extern u32 rejoinRegion;
extern int matchRatings[CompRating::MODE_COUNT];

bool IsActive();
bool IsLobbyActive();
CompRating::Mode GetRatingMode();
SectionId EnterLobby(SectionId id);
bool IsRejoinRoom(u32 groupId, u32 hostPid, int started);
void ApplyDisconnectPenalty();

}  // namespace Comp
}  // namespace Pulsar

#endif
