#include <UI/ExtendedTeamSelect/Result/ExtendedTeamResultTotal.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <Network/Comp/CompRaceResults.hpp>

namespace Pulsar {
namespace UI {

PageId ExtendedTeamResultTotal::GetNextPage() const {
    const SectionId currentId = SectionMgr::sInstance->curSection->sectionId;
    if (currentId >= SECTION_P1_WIFI_FRIEND_VS && currentId <= SECTION_P2_WIFI_FRIEND_COIN)
        return PAGE_WIFI_VS_RESULTS;
    return currentId == SECTION_GP ? PAGE_GP_ENDMENU : PAGE_VS_RACEENDMENU;
}

void ExtendedTeamResultTotal::OnInit() {
    RacedataScenario &scenario = Racedata::sInstance->racesScenario;

    bool teamPresent[TEAM_COUNT] = {};
    for (int i = 0; i < scenario.playerCount; i++) {
        const ExtendedTeamID team = ExtendedTeamManager::sInstance->GetPlayerTeam(i);
        if (team < TEAM_COUNT)
            teamPresent[team] = true;
    }

    int teamCount = 0;
    for (int i = 0; i < TEAM_COUNT; ++i) {
        int score = 0;
        if (teamPresent[i] || Comp::AddMissingTeamScore(i, score)) {
            teamPresent[i] = true;
            ++teamCount;
        }
    }

    int controlLoadedCount = 0;
    this->InitControlGroup(teamCount);
    for (int i = 0; i < TEAM_COUNT; i++) {
        if (!teamPresent[i])
            continue;

        this->AddControl(controlLoadedCount, this->results[controlLoadedCount], 0);
        results[controlLoadedCount].Load((ExtendedTeamID)i, teamCount, controlLoadedCount);

        controlLoadedCount++;
    }
}

bool ExtendedTeamResultTotal::CanEnd() {
    for (int i = 0; i < TEAM_COUNT; i++) {
        if (this->results[i].IsResultAnimDone()) {
            return true;
        }
    }

    return false;
}

void ExtendedTeamResultTotal::FillRows() {
}

}  // namespace UI
}  // namespace Pulsar