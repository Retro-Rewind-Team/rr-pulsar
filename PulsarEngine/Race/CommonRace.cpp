#include <kamek.hpp>
#include <PulsarSystem.hpp>
#include <Gamemodes/OnlineTT/OnlineTT.hpp>
#include <Gamemodes/KO/KOMgr.hpp>
#include <Gamemodes/LapKO/LapKOMgr.hpp>
#include <Network/FroomCPUs.hpp>
#include <Network/Comp/CompRaceResults.hpp>

namespace Pulsar {
// For hooks which are shared by different things

namespace Race {
void UpdatePoints(RacedataScenario &scenario) {
    const GameType oldType = scenario.settings.gametype;
    const System *system = System::sInstance;
    Racedata *racedata = Racedata::sInstance;

    bool forceDefault = false;
    if (system->IsContext(PULSAR_MODE_KO) && system->koMgr->isSpectating)
        forceDefault = true;
    if (forceDefault)
        scenario.settings.gametype = GAMETYPE_DEFAULT;
    bool hasVSGhost = false;
    if (system->IsContext(PULSAR_MODE_OTT)) {
        if (racedata->racesScenario.players[racedata->racesScenario.playerCount - 1].playerType == PLAYER_GHOST) {
            hasVSGhost = true;
            scenario.players[racedata->racesScenario.playerCount - 1].finishPos = racedata->racesScenario.playerCount;
            racedata->racesScenario.playerCount--;
        }
    }
    scenario.UpdatePoints();
    Comp::UpdateScores(scenario);
    FroomCPUs::SaveResults();
    racedata->menusScenario.settings.gametype = oldType;
}
kmCall(0x8085c878, UpdatePoints);
}  // namespace Race
}  // namespace Pulsar
