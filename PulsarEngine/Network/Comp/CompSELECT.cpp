#include <Network/Comp/CompTeams.hpp>
#include <Network/Comp/CompRaceResults.hpp>
#include <Network/PacketExpansion.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <PulsarSystem.hpp>
#include <UI/ExtendedTeamSelect/ExtendedTeamManager.hpp>

namespace Pulsar {
namespace Comp {

u32 pids[PLAYER_COUNT];

void WriteSELECT(Network::PulSELECT &packet, u32 pid) {
    packet.compRating = 0;
    packet.compVote = 0;
    packet.compFormat = FORMAT_NONE;
    memset(packet.compTeams, 0, sizeof(packet.compTeams));
    packet.compPid = 0;
    memset(packet.compScores, 0, sizeof(packet.compScores));
    packet.compRace = 0;
    packet.compDisconnected = 0;

    if (!IsActive())
        return;

    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const RKNet::ControllerSub &sub = controller->subs[controller->currentSub];
    packet.compRating = CompRating::GetRating(GetRatingMode());
    packet.compPid = pid;
    pids[sub.localAid] = pid;
    if (!lobbyActive)
        return;

    packet.compVote = localVote;
    if (format == FORMAT_NONE && sub.localAid == sub.hostAid) {
        DecideFormat(sub);
        if (format != FORMAT_NONE) {
            for (u8 aid = 0; aid < PLAYER_COUNT; ++aid) {
                if ((sub.availableAids & (1 << aid)) == 0)
                    continue;
                Participant &player = participants[aid];
                player.valid = true;
                player.initialAid = aid;
                player.pid = pids[aid];
                player.cr = GetPlayerCR(aid);
            }
        }
    }

    packet.compFormat = format;
    packet.compRace = SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber;
    for (u32 aid = 0; aid < PLAYER_COUNT; ++aid) {
        packet.compTeams[aid / 2] |= (teams[aid] & 0xF) << (aid % 2 * 4);
        const Participant &participant = participants[aid];
        if (!participant.valid)
            continue;
        // Scores stay keyed by original aid across rejoins.
        packet.compRoster.pids[participant.initialAid] = participant.pid;
        packet.compRoster.ratings[participant.initialAid] = participant.cr;
        packet.compScores[participant.initialAid] = participant.GetScore();
        if (participant.rejoined)
            packet.compRoster.rejoined |= 1 << participant.initialAid;
        if (participant.disconnected) {
            packet.compDisconnected |= 1 << participant.initialAid;
            if (participant.disconnectRace == 0)
                packet.compRoster.firstRacePoints[participant.initialAid] = participant.firstRacePoints;
        }
    }

    if (rejoining)
        packet.playersData[0].sumPoints = participants[sub.localAid].GetScore();
}

// A returning profile can occupy a different connection slot.
static void RestorePlayerSlot(u8 aid) {
    const u32 pid = pids[aid];
    if (pid == 0)
        return;
    for (u8 other = 0; other < PLAYER_COUNT; ++other) {
        if (other == aid || !participants[other].valid || participants[other].pid != pid)
            continue;
        const Participant participant = participants[other];
        participants[other] = participants[aid];
        participants[aid] = participant;
        const u8 team = teams[other];
        teams[other] = teams[aid];
        teams[aid] = team;
        return;
    }
}

void ReadSELECT(u8 aid, const Network::PulSELECT &packet) {
    ratings[aid] = packet.compRating;
    pids[aid] = packet.compPid;
    if (!IsLobbyActive())
        return;

    votes[aid] = packet.compVote;
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const RKNet::ControllerSub &sub = controller->subs[controller->currentSub];
    RestorePlayerSlot(aid);
    RestorePlayerSlot(sub.localAid);

    Participant &participant = participants[aid];
    if (participant.valid && participant.disconnected && packet.compPid != 0 && participant.pid == packet.compPid) {
        participant.disconnected = false;
        participant.rejoined = true;
        participant.score = participant.GetScore();
        participant.disconnectPoints = 0;
        --disconnectCount;
        SetPlayerTeams();
    }

    if (aid != sub.hostAid || packet.compFormat >= FORMAT_COUNT)
        return;

    u8 hostTeams[PLAYER_COUNT];
    for (u32 i = 0; i < PLAYER_COUNT; ++i) {
        hostTeams[i] = (packet.compTeams[i / 2] >> (i % 2 * 4)) & 0xF;
        if (hostTeams[i] >= UI::TEAM_COUNT)
            return;
    }
    if (lastResultsRace < 0 && !rejoining && packet.compRoster.pids[aid] != 0) {
        for (u8 i = 0; i < PLAYER_COUNT; ++i) {
            Participant &player = participants[i];
            const u32 pid = packet.compRoster.pids[i];
            if (pid == 0) {
                if (player.disconnected)
                    --disconnectCount;
                player = Participant();
                continue;
            }
            player.valid = true;
            player.initialAid = i;
            player.pid = pid;
            player.cr = packet.compRoster.ratings[i];
            if ((packet.compDisconnected & (1 << i)) || !(sub.availableAids & (1 << i)))
                DisconnectPlayer(i);
        }
    }
    if (format != packet.compFormat || memcmp(teams, hostTeams, sizeof(teams)) != 0) {
        format = packet.compFormat;
        memcpy(teams, hostTeams, sizeof(teams));
        System::sInstance->UpdateContext();
        SetPlayerTeams();
    }
    if (!rejoining)
        return;

    OnlineParams &params = SectionMgr::sInstance->sectionParams->onlineParams;
    params.currentRaceNumber = packet.compRace;
    if (packet.engineClass != 0)
        params.engineClass = packet.engineClass;

    lastResultsRace = packet.compRace - 1;
    disconnectCount = 0;
    for (u8 i = 0; i < PLAYER_COUNT; ++i) {
        Participant &player = participants[i];
        if (!player.valid)
            continue;
        const bool disconnected = (packet.compDisconnected & (1 << player.initialAid)) != 0;
        disconnectCount += disconnected;
        player.firstRacePoints = packet.compRoster.firstRacePoints[player.initialAid];
        player.disconnectRace = player.firstRacePoints ? 0 : packet.compRace;
        player.disconnected = disconnected;
        player.rejoined = (packet.compRoster.rejoined & (1 << player.initialAid)) != 0;
        player.score = packet.compScores[player.initialAid];
        player.disconnectPoints = 0;
    }
    SetPlayerTeams();
}

}  // namespace Comp
}  // namespace Pulsar
