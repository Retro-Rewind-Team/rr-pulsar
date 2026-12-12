#ifndef _PULSAR_COMP_TEAMS_
#define _PULSAR_COMP_TEAMS_

#include <Network/Comp/CompLobby.hpp>

namespace RKNet {
struct ControllerSub;
}

namespace Pulsar {
namespace Network {
struct PulSELECT;
}
namespace Comp {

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

static const u8 playersPerTeam[FORMAT_COUNT] = {1, 2, 3, 4, 6};

extern u8 format;
extern u8 localVote;
extern u8 votes[PLAYER_COUNT];
extern u8 teams[PLAYER_COUNT];
extern u32 pids[PLAYER_COUNT];
extern u32 ratings[PLAYER_COUNT];

bool IsTeamRace();
bool IsFormatVoteActive();
u32 GetPlayerCR(u8 aid);
void DecideFormat(const RKNet::ControllerSub &sub);
void SetPlayerTeams();
void WriteSELECT(Network::PulSELECT &packet, u32 pid);
void ReadSELECT(u8 aid, const Network::PulSELECT &packet);

}  // namespace Comp
}  // namespace Pulsar

#endif
