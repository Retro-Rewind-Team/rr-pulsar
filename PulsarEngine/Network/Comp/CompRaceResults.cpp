#include <Network/Comp/CompRaceResults.hpp>
#include <Network/Comp/CompTeams.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <PulsarSystem.hpp>

namespace Pulsar {
namespace Comp {

Participant participants[PLAYER_COUNT];
s32 lastResultsRace;
u32 disconnectCount;

void PrepareRace() {
    if (!IsLobbyActive())
        return;

    rejoining = false;
    RacedataScenario &scenario = Racedata::sInstance->menusScenario;
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    for (u32 player = 0; player < PLAYER_COUNT; ++player) {
        RacedataPlayer &racePlayer = scenario.players[player];
        if (racePlayer.playerType != PLAYER_REAL_LOCAL && racePlayer.playerType != PLAYER_REAL_ONLINE)
            continue;
        racePlayer.score = racePlayer.previousScore;
        const u8 aid = controller->aidsBelongingToPlayerIds[player];
        if (aid >= PLAYER_COUNT)
            continue;
        Participant &participant = participants[aid];
        if (!participant.valid) {
            participant.valid = true;
            participant.initialAid = aid;
            participant.pid = pids[aid];
            participant.cr = GetPlayerCR(aid);
        }
        memcpy(participant.name, SectionMgr::sInstance->sectionParams->playerMiis.GetMii(player)->info.name, sizeof(participant.name));
    }

    SetPlayerTeams();
}

void UpdateScores(const RacedataScenario &scenario) {
    if (!IsLobbyActive())
        return;

    // Cup panes require private VS.
    Racedata::sInstance->racesScenario.settings.gamemode = MODE_PRIVATE_VS;
    const s32 race = SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber;
    if (gpFinished || race == lastResultsRace)
        return;
    lastResultsRace = race;

    // All zero remote times indicate a local disconnect.
    bool hasOtherFinish = false;
    for (u32 player = 0; player < scenario.playerCount; ++player) {
        if (scenario.players[player].playerType == PLAYER_REAL_LOCAL)
            continue;
        const Timer &time = *Raceinfo::sInstance->players[player]->raceFinishTime;
        if (time.minutes != 0 || time.seconds != 0 || time.milliseconds != 0) {
            hasOtherFinish = true;
            break;
        }
    }
    if (scenario.playerCount > 1 && !hasOtherFinish) {
        ApplyDisconnectPenalty();
        return;
    }

    for (u8 aid = 0; aid < PLAYER_COUNT; ++aid) {
        Participant &participant = participants[aid];
        participant.previousTotal = participant.GetScore();
        participant.present = false;
    }

    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    for (u32 player = 0; player < scenario.playerCount; ++player) {
        const u8 aid = controller->aidsBelongingToPlayerIds[player];
        if (aid >= PLAYER_COUNT)
            continue;
        Participant &participant = participants[aid];
        if (!participant.valid) {
            participant.valid = true;
            participant.initialAid = aid;
            participant.pid = pids[aid];
            participant.cr = GetPlayerCR(aid);
        }
        participant.present = true;
        participant.score = scenario.players[player].score;
    }

    for (u8 aid = 0; aid < PLAYER_COUNT; ++aid) {
        Participant &participant = participants[aid];
        if (!participant.valid || !participant.disconnected)
            continue;
        if (participant.disconnectRace == 0) {
            if (participant.firstRacePoints == 0)
                participant.firstRacePoints = participant.present ? 45 : 54;
            const u32 total = participant.firstRacePoints * (race + 1) / RACE_COUNT;
            participant.disconnectPoints = total > participant.score ? total - participant.score : 0;
        } else if (!participant.present) {
            participant.disconnectPoints += 3;
        }
    }
    if (race >= RACE_COUNT - 1 || disconnectCount >= 4)
        FinishGP();
}

void DisconnectPlayer(u8 aid) {
    if (!IsLobbyActive() || gpFinished || aid >= PLAYER_COUNT)
        return;
    Participant &participant = participants[aid];
    if (!participant.valid || participant.disconnected)
        return;

    participant.disconnected = true;
    participant.disconnectRace = lastResultsRace + 1;
    ++disconnectCount;

    const s32 race = SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber;
    if (disconnectCount >= 4 && lastResultsRace != race)
        System::sInstance->netMgr.racesPerGP = race < 0 ? 0 : race;
}

u16 GetDisconnectPoints(u8 player) {
    if (!IsLobbyActive())
        return 0;
    const u8 aid = RKNet::Controller::sInstance->aidsBelongingToPlayerIds[player];
    return aid < PLAYER_COUNT ? participants[aid].disconnectPoints : 0;
}

bool AddMissingTeamScore(u8 team, int &score) {
    if (!IsLobbyActive())
        return false;
    bool hasMissingPlayer = false;
    for (u8 aid = 0; aid < PLAYER_COUNT; ++aid) {
        const Participant &participant = participants[aid];
        if (!participant.valid || !participant.disconnected || participant.present || teams[aid] != team)
            continue;
        score += participant.GetScore();
        hasMissingPlayer = true;
    }
    return hasMissingPlayer;
}

}  // namespace Comp
}  // namespace Pulsar
