#ifndef _PULSAR_COMP_RACE_RESULTS_
#define _PULSAR_COMP_RACE_RESULTS_

#include <Network/Comp/CompLobby.hpp>
#include <MarioKartWii/Race/RaceData.hpp>

namespace Pulsar {
namespace Comp {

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
    u16 firstRacePoints;
    u16 previousTotal;
    u32 cr;
    s32 ratingChange;
    wchar_t name[11];

    u32 GetScore() const {
        return score + disconnectPoints;
    }
};

extern Participant participants[PLAYER_COUNT];
extern s32 lastResultsRace;
extern u32 disconnectCount;

void PrepareRace();
void UpdateScores(const RacedataScenario &scenario);
void DisconnectPlayer(u8 aid);
u16 GetDisconnectPoints(u8 player);
bool AddMissingTeamScore(u8 team, int &score);
void FinishGP();

}  // namespace Comp
}  // namespace Pulsar

#endif
