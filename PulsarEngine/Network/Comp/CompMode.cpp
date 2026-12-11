#include <Network/Comp/CompMode.hpp>
#include <Network/Rating/CompRating.hpp>
#include <Network/Network.hpp>
#include <Network/PacketExpansion.hpp>
#include <MarioKartWii/RKNet/PacketMgr.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <core/rvl/DWC/DWCMatch.hpp>
#include <MarioKartWii/UI/Page/Other/SELECTStageMgr.hpp>
#include <MarioKartWii/UI/Page/Other/WWRaceSupporting.hpp>
#include <MarioKartWii/RKNet/SELECT.hpp>
#include <MarioKartWii/System/Random.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <UI/ExtendedTeamSelect/ExtendedTeamManager.hpp>
#include <PulsarSystem.hpp>
#include <GlobalFunction.hpp>

namespace Pulsar {
namespace Comp {

bool IsCompModeActive() {
    const u32 region = System::sInstance->netMgr.region;
    return region >= Network::REGION_COMP_RETRO && region <= Network::REGION_COMP_VANILLA && IsOnlineConnected();
}

CompRating::Mode GetCompMode() {
    return static_cast<CompRating::Mode>(System::sInstance->netMgr.region - Network::REGION_COMP_RETRO);
}

bool IsCompLobbyActive() {
    return lobbyActive && IsCompModeActive();
}

bool IsCompTeamFormat() {
    return IsCompLobbyActive() && format != FORMAT_NONE && format != FORMAT_FFA;
}

bool IsFormatVoteActive() {
    return IsCompLobbyActive() && format == FORMAT_NONE && !rejoining;
}

u32 GetPlayerRating(u8 aid) {
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    if (aid == controller->subs[controller->currentSub].localAid)
        return CompRating::GetRating(GetCompMode());
    return ratings[aid] != 0 ? ratings[aid] : CompRating::defaultRating;
}

// Wait five seconds at capacity before suspending matchmaking.
static void CloseCompRoomAtFull(RKNet::Controller *controller) {
    if (IsCompModeActive() && !lobbyActive) {
        if (controller->subs[controller->currentSub].playerCount < PLAYER_COUNT) {
            fullFrames = 0;
            return;
        }
        if (++fullFrames < 300)
            return;
    }
    controller->SetVoteMatchmakingSuspend();
}
kmCall(0x80663e64, CloseCompRoomAtFull);

static void UpdateCompRejoinWindow(RKNet::PacketMgr *packets) {
    packets->UpdateAsRacer();
    if (!IsCompLobbyActive())
        return;

    // DWC needs a vote from each racer, even when the native spectator branch is skipped.
    RKNet::Controller *controller = RKNet::Controller::sInstance;
    const s32 race = SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber;
    if (Raceinfo::sInstance->stage == RACESTAGE_RACE && !gpFinished && disconnectCount > 0 && disconnectCount < 4 && race < static_cast<s32>(RACE_COUNT) - 1)
        controller->SetVoteMatchmakingUnsuspend();
    else
        controller->SetVoteMatchmakingSuspend();
}
kmCall(0x806537f4, UpdateCompRejoinWindow);

static bool IsCompRoomClosedTo(u32 pid) {
    if (DWC::GetSuspendMatch())
        return true;
    if (!IsCompLobbyActive())
        return false;
    for (u8 aid = 0; aid < 12; ++aid) {
        const Participant &participant = participants[aid];
        if (participant.valid && participant.disconnected && !participant.rejoined && participant.pid == pid)
            return false;
    }
    return true;
}

asmFunc CheckCompRejoin() {
    ASM(
        nofralloc;
        mr r3, r28;
        b IsCompRoomClosedTo;
    )
}
kmCall(0x800dea54, CheckCompRejoin);

// Use friend-room sections for the GP UI while keeping public matchmaking.
SectionId SetCompToPrivateLobby(SectionId id) {
    if (!IsCompModeActive())
        return id;
    if (id == SECTION_P1_WIFI_VS_VOTING) {
        if (!lobbyActive) {
            lobbyActive = true;
            fullFrames = 0;
            System::sInstance->netMgr.racesPerGP = RACE_COUNT - 1;
            if (rejoinGroupId != 0) {
                rejoinGroupId = 0;
                rejoining = true;
                rejoined = true;
                CompRating::SetPendingPenalty(GetCompMode(), CompRating::rejoinDisconnectPenalty);
            } else {
                gpFinished = false;
                lastResultsRace = -1;
                disconnectCount = 0;
                localVote = 0;
                format = FORMAT_NONE;
                memset(votes, 0, sizeof(votes));
                memset(teams, 0, sizeof(teams));
                memset(participants, 0, sizeof(participants));
                rejoining = false;
                rejoined = false;
                CompRating::SetPendingPenalty(GetCompMode(), CompRating::disconnectPenalty);
            }
        }
        return SECTION_P1_WIFI_FROOM_VS_VOTING;
    }
    if (id == SECTION_P1_WIFI_VS)
        return SECTION_P1_WIFI_FRIEND_VS;
    return id;
}

// Voting checks use the public section rules so a migrated host can keep the room open.
static SectionId MigrateCompHost(SectionId id) {
    return id == SECTION_P1_WIFI_FROOM_VS_VOTING && IsCompModeActive() ? SECTION_P1_WIFI_VS_VOTING : id;
}

static void MigrateCompHostRaceEnd(Pages::WWRaceEndWait *page) {
    SectionMgr *sectionMgr = SectionMgr::sInstance;
    if (page->state != 0 || sectionMgr->curSection->sectionId != SECTION_P1_WIFI_FRIEND_VS || !IsCompModeActive()) {
        page->Pages::WWRaceEndWait::AfterControlUpdate();
        return;
    }

    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const RKNet::ControllerSub &sub = controller->subs[controller->currentSub];
    if (sub.connectionCount <= 1 || sub.matchingSuspended) {
        sectionMgr->SetNextSection(SECTION_P1_WIFI_VS_VOTING, 0);
        page->state = 1;
    }
}
kmWritePointer(0x808c024c, MigrateCompHostRaceEnd);

static RKNet::SELECTHandler *CreateCompSELECT(RKNet::OnlineMode mode) {
    if (SectionMgr::sInstance->curSection->sectionId == SECTION_P1_WIFI_FROOM_VS_VOTING && IsCompModeActive())
        mode = RKNet::ONLINEMODE_PUBLIC_VS;
    return RKNet::SELECTHandler::CreateInstance(mode);
}
kmCall(0x8064fd68, CreateCompSELECT);

// VotingBackPage::AfterCalc resets the room records in friend room sections
asmFunc MigrateCompHostVotingUpdate() {
    ASM(
        nofralloc;
        stwu r1, -0x40(r1);
        stw r0, 0x8(r1);
        mflr r0;
        stw r0, 0x44(r1);
        stw r3, 0xC(r1);
        stw r4, 0x10(r1);
        stw r5, 0x14(r1);
        stw r6, 0x18(r1);
        stw r7, 0x1C(r1);
        stw r8, 0x20(r1);
        stw r9, 0x24(r1);
        stw r10, 0x28(r1);
        stw r11, 0x2C(r1);
        stw r12, 0x30(r1);
        lwz r3, 0x0(r3);
        bl MigrateCompHost;
        stw r3, 0x8(r1);
        lwz r3, 0xC(r1);
        lwz r4, 0x10(r1);
        lwz r5, 0x14(r1);
        lwz r6, 0x18(r1);
        lwz r7, 0x1C(r1);
        lwz r8, 0x20(r1);
        lwz r9, 0x24(r1);
        lwz r10, 0x28(r1);
        lwz r11, 0x2C(r1);
        lwz r12, 0x30(r1);
        lwz r0, 0x44(r1);
        mtlr r0;
        lwz r0, 0x8(r1);
        addi r1, r1, 0x40;
        blr;
    )
}
kmCall(0x8065035c, MigrateCompHostVotingUpdate);

// Vote::BeforeCalc validates the room by section after the vote
asmFunc MigrateCompHostVotePage() {
    ASM(
        nofralloc;
        stwu r1, -0x40(r1);
        stw r0, 0x8(r1);
        mflr r0;
        stw r0, 0x44(r1);
        stw r3, 0xC(r1);
        stw r4, 0x10(r1);
        stw r5, 0x14(r1);
        stw r7, 0x18(r1);
        stw r8, 0x1C(r1);
        stw r9, 0x20(r1);
        stw r10, 0x24(r1);
        stw r11, 0x28(r1);
        stw r12, 0x2C(r1);
        lwz r3, 0x0(r3);
        bl MigrateCompHost;
        mr r6, r3;
        lwz r3, 0xC(r1);
        lwz r4, 0x10(r1);
        lwz r5, 0x14(r1);
        lwz r7, 0x18(r1);
        lwz r8, 0x1C(r1);
        lwz r9, 0x20(r1);
        lwz r10, 0x24(r1);
        lwz r11, 0x28(r1);
        lwz r12, 0x2C(r1);
        lwz r0, 0x44(r1);
        mtlr r0;
        lwz r0, 0x8(r1);
        addi r1, r1, 0x40;
        blr;
    )
}
kmCall(0x806438ac, MigrateCompHostVotePage);

// Highest CR first, each player joins the non-full team with the lowest CR total, ties picked randomly
static void AssignTeams(const RKNet::ControllerSub &sub) {
    memset(teams, 0, sizeof(teams));
    if (format == FORMAT_FFA)
        return;

    u8 aids[12];
    u32 count = 0;
    for (u8 aid = 0; aid < 12; ++aid) {
        if ((sub.availableAids & (1 << aid)) == 0)
            continue;
        u32 pos = count++;
        while (pos > 0 && GetPlayerRating(aids[pos - 1]) < GetPlayerRating(aid)) {
            aids[pos] = aids[pos - 1];
            --pos;
        }
        aids[pos] = aid;
    }

    const u32 size = playersPerTeam[format];
    const u32 teamCount = (count + size - 1) / size;
    u32 totals[UI::TEAM_COUNT] = {};
    u32 sizes[UI::TEAM_COUNT] = {};
    Random random;
    u8 colors[UI::TEAM_COUNT] = {0, 1, 2, 3, 4, 5};
    for (u32 i = UI::TEAM_COUNT; i > 1; --i) {
        const u32 other = random.NextLimited(i);
        const u8 color = colors[i - 1];
        colors[i - 1] = colors[other];
        colors[other] = color;
    }
    for (u32 i = 0; i < count; ++i) {
        u32 best = teamCount;
        u32 tied = 0;
        for (u32 team = 0; team < teamCount; ++team) {
            if (sizes[team] >= size)
                continue;
            if (best == teamCount || totals[team] < totals[best]) {
                best = team;
                tied = 1;
            } else if (totals[team] == totals[best] && random.NextLimited(++tied) == 0) {
                best = team;
            }
        }
        teams[aids[i]] = colors[best];
        totals[best] += GetPlayerRating(aids[i]);
        ++sizes[best];
    }
}

// The VR and vote pages look up team colors by aid.
static void ApplyTeams() {
    if (!IsCompTeamFormat())
        return;
    UI::ExtendedTeamManager *manager = UI::ExtendedTeamManager::sInstance;
    for (u8 aid = 0; aid < 12; ++aid) {
        manager->SetPlayerIndexes(aid, aid * 2, aid, 0);
        manager->SetPlayerTeam(aid, static_cast<UI::ExtendedTeamID>(teams[aid]));
    }
}

// Wait for every player to vote or time out before deciding the format.
static void DecideFormat(const RKNet::ControllerSub &sub) {
    u32 counts[FORMAT_COUNT] = {};
    for (u8 aid = 0; aid < 12; ++aid) {
        if ((sub.availableAids & (1 << aid)) == 0)
            continue;
        const u8 vote = aid == sub.localAid ? localVote : votes[aid];
        if (vote == 0)
            return;
        if (vote <= FORMAT_COUNT)
            ++counts[vote - 1];
    }

    u32 best = 0;
    u32 tied = 0;
    for (u32 i = 0; i < FORMAT_COUNT; ++i) {
        if (counts[i] > best) {
            best = counts[i];
            tied = 1;
        } else if (counts[i] == best && best != 0) {
            ++tied;
        }
    }
    format = FORMAT_FFA;
    if (best != 0) {
        Random random;
        u32 pick = random.NextLimited(tied);
        for (u32 i = 0; i < FORMAT_COUNT; ++i) {
            if (counts[i] == best && pick-- == 0) {
                format = i;
                break;
            }
        }
    }
    AssignTeams(sub);
    System::sInstance->UpdateContext();
    ApplyTeams();
}

static u32 GetTotalScore(const Participant &participant) {
    return participant.score + participant.disconnectPoints;
}

void FillSELECT(Network::PulSELECT &packet) {
    packet.compRating = 0;
    packet.compVote = 0;
    packet.compFormat = FORMAT_NONE;
    memset(packet.compTeams, 0, sizeof(packet.compTeams));
    packet.compPid = 0;
    memset(packet.compScores, 0, sizeof(packet.compScores));
    packet.compRace = 0;
    packet.compDisconnected = 0;
    if (!IsCompModeActive())
        return;
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const RKNet::ControllerSub &sub = controller->subs[controller->currentSub];
    const RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    packet.compRating = CompRating::GetRating(GetCompMode());
    packet.compPid = save.licenses[save.curLicenseId].dwcAccUserData.gsProfileId;
    pids[sub.localAid] = packet.compPid;
    if (!lobbyActive)
        return;

    packet.compVote = localVote;
    if (format == FORMAT_NONE && sub.localAid == sub.hostAid)
        DecideFormat(sub);
    packet.compFormat = format;
    for (u32 aid = 0; aid < 12; ++aid) packet.compTeams[aid / 2] |= (teams[aid] & 0xF) << (aid % 2 * 4);
    packet.compRace = SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber;
    for (u32 aid = 0; aid < 12; ++aid) {
        const Participant &participant = participants[aid];
        if (!participant.valid)
            continue;
        // The initial aid follows the participant when their connection gets a new aid.
        packet.compScores[participant.initialAid] = GetTotalScore(participant);
        if (participant.disconnected)
            packet.compDisconnected |= 1 << participant.initialAid;
    }
    // The GP points everyone shows for a player are the ones that player sends
    if (rejoining)
        packet.playersData[0].sumPoints = GetTotalScore(participants[sub.localAid]);
}

// A rejoining player comes back on a new aid, so their participant and team move to it on every client
static void MoveParticipant(u8 aid, u32 pid) {
    if (pid == 0)
        return;
    for (u8 other = 0; other < 12; ++other) {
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

void ReceiveSELECT(u8 aid, const Network::PulSELECT &packet) {
    ratings[aid] = packet.compRating;
    pids[aid] = packet.compPid;
    if (!IsCompLobbyActive())
        return;
    votes[aid] = packet.compVote;
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const RKNet::ControllerSub &sub = controller->subs[controller->currentSub];
    MoveParticipant(aid, packet.compPid);
    MoveParticipant(sub.localAid, pids[sub.localAid]);

    // The disconnect points become part of the score, so the restored total keeps counting from here
    Participant &participant = participants[aid];
    if (participant.valid && participant.disconnected && packet.compPid != 0 && participant.pid == packet.compPid) {
        participant.disconnected = false;
        participant.rejoined = true;
        participant.score += participant.disconnectPoints;
        participant.disconnectPoints = 0;
        --disconnectCount;
        ApplyTeams();
    }
    if (aid != sub.hostAid || packet.compFormat >= FORMAT_COUNT)
        return;

    if (format == FORMAT_NONE) {
        format = packet.compFormat;
        for (u32 i = 0; i < 12; ++i) teams[i] = packet.compTeams[i / 2] >> (i % 2 * 4) & 0xF;
        System::sInstance->UpdateContext();
        ApplyTeams();
    }
    if (!rejoining)
        return;

    SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber = packet.compRace;
    lastResultsRace = packet.compRace - 1;
    disconnectCount = 0;
    for (u8 player = 0; player < 12; ++player) {
        Participant &participant = participants[player];
        if (!participant.valid)
            continue;
        const bool disconnected = (packet.compDisconnected >> participant.initialAid & 1) != 0;
        disconnectCount += disconnected;
        if (disconnected && !participant.disconnected)
            participant.disconnectRace = packet.compRace;
        participant.disconnected = disconnected;
        participant.score = packet.compScores[participant.initialAid];
        participant.disconnectPoints = 0;
    }
    ApplyTeams();
}

// The race scenario is only public so a host disconnect migrates instead of ending the room
static void UpdateCompOnlineParams(Pages::SELECTStageMgr *page) {
    page->UpdateOnlineParams();
    if (IsCompLobbyActive())
        Racedata::sInstance->menusScenario.settings.gamemode = MODE_PUBLIC_VS;
}
kmCall(0x80643cf0, UpdateCompOnlineParams);

void OnPrepareRace() {
    if (!IsCompLobbyActive())
        return;
    rejoining = false;
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    for (u32 player = 0; player < 12; ++player) {
        RacedataPlayer &racePlayer = Racedata::sInstance->menusScenario.players[player];
        if (racePlayer.playerType != PLAYER_REAL_LOCAL && racePlayer.playerType != PLAYER_REAL_ONLINE)
            continue;
        racePlayer.score = racePlayer.previousScore;
        const u8 aid = controller->aidsBelongingToPlayerIds[player];
        if (aid >= 12 || participants[aid].valid)
            continue;
        participants[aid].valid = true;
        participants[aid].initialAid = aid;
        participants[aid].pid = pids[aid];
        participants[aid].cr = GetPlayerRating(aid);
        memcpy(participants[aid].name, SectionMgr::sInstance->sectionParams->playerMiis.GetMii(player)->info.name, sizeof(participants[aid].name));
    }

    // The extended teams vote page sync matches the players by aid
    ApplyTeams();
}

static float GetPerformance(u32 score, const u32 *scores, u32 count) {
    if (count <= 1)
        return 0.5f;
    u32 better = 0;
    u32 tied = 0;
    for (u32 i = 0; i < count; ++i) {
        if (scores[i] > score)
            ++better;
        else if (scores[i] == score)
            ++tied;
    }
    const float rank = static_cast<float>(better) + static_cast<float>(tied - 1) * 0.5f;
    return 1.0f - rank / static_cast<float>(count - 1);
}

// Average of the individual and team deltas in team formats
static s32 GetFinalDelta(u8 player) {
    const u32 cr = participants[player].cr;
    const u32 playerScore = GetTotalScore(participants[player]);
    const bool isTeam = format != FORMAT_NONE && format != FORMAT_FFA;

    u32 scores[12];
    u32 opponents[12];
    u32 count = 0;
    u32 opponentCount = 0;
    bool reducedLoss = false;
    for (u8 aid = 0; aid < 12; ++aid) {
        const Participant &participant = participants[aid];
        if (!participant.valid)
            continue;
        scores[count++] = GetTotalScore(participant);
        if (aid != player)
            opponents[opponentCount++] = participant.cr;
        if (isTeam && aid != player && teams[aid] == teams[player] && playerScore >= 85 && GetTotalScore(participant) * 3 <= playerScore)
            reducedLoss = true;
    }
    const float individualPerformance = GetPerformance(playerScore, scores, count);
    s32 delta = CompRating::GetRatingDelta(cr, individualPerformance, CompRating::GetExpectedPerformance(cr, opponents, opponentCount), reducedLoss);

    if (isTeam) {
        u32 teamScores[UI::TEAM_COUNT] = {};
        u32 teamRatings[UI::TEAM_COUNT] = {};
        u32 teamSizes[UI::TEAM_COUNT] = {};
        for (u8 aid = 0; aid < 12; ++aid) {
            if (!participants[aid].valid)
                continue;
            teamScores[teams[aid]] += GetTotalScore(participants[aid]);
            teamRatings[teams[aid]] += participants[aid].cr;
            ++teamSizes[teams[aid]];
        }
        const u8 playerTeam = teams[player];
        u32 presentScores[UI::TEAM_COUNT];
        u32 opponentRatings[UI::TEAM_COUNT];
        u32 teamCount = 0;
        u32 opponentTeams = 0;
        for (u32 team = 0; team < UI::TEAM_COUNT; ++team) {
            if (teamSizes[team] == 0)
                continue;
            presentScores[teamCount++] = teamScores[team];
            if (team != playerTeam)
                opponentRatings[opponentTeams++] = teamRatings[team] / teamSizes[team];
        }
        const u32 teamRating = teamRatings[playerTeam] / teamSizes[playerTeam];
        const float teamPerformance = GetPerformance(teamScores[playerTeam], presentScores, teamCount);
        const s32 teamDelta = CompRating::GetRatingDelta(cr, teamPerformance, CompRating::GetExpectedPerformance(teamRating, opponentRatings, opponentTeams), reducedLoss);
        delta = (delta + teamDelta) / 2;
    }
    // Early termination waives losses and caps gains based on races completed.
    const s32 racesPlayed = lastResultsRace + 1;
    if (disconnectCount >= 4 && racesPlayed <= 4)
        delta = 0;
    else if (disconnectCount >= 4 && static_cast<s32>(RACE_COUNT) - racesPlayed > 4)
        delta = delta < 0 ? 0 : delta / 4;

    s32 newRating = static_cast<s32>(cr) + delta;
    newRating = newRating < static_cast<s32>(CompRating::minRating) ? CompRating::minRating : newRating > static_cast<s32>(CompRating::maxRating) ? CompRating::maxRating : newRating;
    return newRating - static_cast<s32>(cr);
}

// Calculate all displayed deltas and persist the local player's CR.
static void ApplyFinalRating() {
    if (gpFinished)
        return;
    gpFinished = true;
    for (u8 aid = 0; aid < 12; ++aid) {
        if (participants[aid].valid)
            participants[aid].ratingChange = GetFinalDelta(aid);
    }
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const u8 localAid = controller->subs[controller->currentSub].localAid;
    const Participant &local = participants[localAid];
    if (local.valid)
        CompRating::SetRating(GetCompMode(), local.cr + local.ratingChange);
}

void ApplyDisconnectPenalty() {
    if (!lobbyActive || gpFinished)
        return;
    lobbyActive = false;
    const CompRating::Mode mode = GetCompMode();
    const u32 cr = CompRating::GetRating(mode);
    const u32 penalty = rejoined ? CompRating::rejoinDisconnectPenalty : CompRating::disconnectPenalty;
    CompRating::SetRating(mode, cr > penalty ? cr - penalty : 0);
    if (!rejoined && SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber < static_cast<s32>(RACE_COUNT) - 1) {
        rejoinGroupId = lobbyGroupId;
        rejoinRegion = System::sInstance->netMgr.region;
        rejoinAttempts = 0;
    }
}

// First-race disconnects spread a fixed total across the GP. Later disconnects add three per missed race.
void OnRaceResults(const RacedataScenario &scenario) {
    if (!IsCompLobbyActive())
        return;
    // The race ran as public VS, but the GP results only fill the cup panes for private VS
    Racedata::sInstance->racesScenario.settings.gamemode = MODE_PRIVATE_VS;
    const s32 race = SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber;
    if (gpFinished || race == lastResultsRace)
        return;
    lastResultsRace = race;

    // Every other racer finishing at 0:00.000 means this player was the one who lost the room
    bool hasOtherFinish = false;
    for (u32 player = 0; player < scenario.playerCount; ++player) {
        const Timer &time = *Raceinfo::sInstance->players[player]->raceFinishTime;
        if (scenario.players[player].playerType != PLAYER_REAL_LOCAL && (time.minutes != 0 || time.seconds != 0 || time.milliseconds != 0))
            hasOtherFinish = true;
    }
    if (scenario.playerCount > 1 && !hasOtherFinish) {
        ApplyDisconnectPenalty();
        return;
    }

    for (u8 aid = 0; aid < 12; ++aid) participants[aid].previousTotal = GetTotalScore(participants[aid]);
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    bool present[12] = {};
    for (u32 player = 0; player < scenario.playerCount; ++player) {
        const u8 aid = controller->aidsBelongingToPlayerIds[player];
        if (aid >= 12 || !participants[aid].valid)
            continue;
        present[aid] = true;
        participants[aid].score = scenario.players[player].score;
    }
    for (u8 aid = 0; aid < 12; ++aid) {
        Participant &participant = participants[aid];
        participant.present = present[aid];
        if (!participant.valid || !participant.disconnected)
            continue;
        // The results already show the game score, so only the rest of the spread total is added on top
        if (participant.disconnectRace == 0) {
            if (participant.firstRaceDisconnectPoints == 0)
                participant.firstRaceDisconnectPoints = present[aid] ? 45 : 54;
            const u32 total = participant.firstRaceDisconnectPoints * (race + 1) / RACE_COUNT;
            participant.disconnectPoints = total > participant.score ? total - participant.score : 0;
        } else if (!present[aid]) {
            participant.disconnectPoints += 3;
        }
    }
    if (race >= static_cast<s32>(RACE_COUNT) - 1 || disconnectCount >= 4)
        ApplyFinalRating();
}

void OnPlayerDisconnect(u8 aid) {
    if (!IsCompLobbyActive() || gpFinished || aid >= 12 || !participants[aid].valid || participants[aid].disconnected)
        return;
    const s32 race = SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber;
    participants[aid].disconnected = true;
    // The race number only changes once the next race loads, so the handled results tell which results they miss first
    participants[aid].disconnectRace = lastResultsRace + 1;
    // Four disconnects end the GP after the current race, or from the frame hook when its results were already handled
    if (++disconnectCount >= 4 && lastResultsRace != race)
        System::sInstance->netMgr.racesPerGP = race < 0 ? 0 : race;
}

u16 GetDisconnectPoints(u8 player) {
    if (!IsCompLobbyActive())
        return 0;
    const u8 aid = RKNet::Controller::sInstance->aidsBelongingToPlayerIds[player];
    return aid < 12 ? participants[aid].disconnectPoints : 0;
}

// Score of the team's disconnected players missing from the results, including their disconnect points
bool GetMissingTeamScore(u8 team, int &score) {
    if (!IsCompLobbyActive())
        return false;
    bool hasMissingPlayer = false;
    for (u8 aid = 0; aid < 12; ++aid) {
        const Participant &participant = participants[aid];
        if (participant.valid && participant.disconnected && !participant.present && teams[aid] == team) {
            score += GetTotalScore(participant);
            hasMissingPlayer = true;
        }
    }
    return hasMissingPlayer;
}

static void EndCompLobbyWhenFinished() {
    if (!lobbyActive)
        return;
    RKNet::Controller *controller = RKNet::Controller::sInstance;
    // The connection state only reaches ROOM at some points of the lobby, so only a lost room or shutdown counts
    const bool isConnected = controller != nullptr && controller->roomType != RKNet::ROOMTYPE_NONE && controller->connectionState != RKNet::CONNECTIONSTATE_SHUTDOWN
      && controller->connectionState <= RKNet::CONNECTIONSTATE_ROOM;
    if (gpFinished) {
        if (SectionMgr::sInstance->curSection->sectionId != SECTION_P1_WIFI) {
            SectionMgr::sInstance->SetNextSection(SECTION_P1_WIFI, 0);
            return;
        }
        // Same room reset the voting page uses when it drops a player back to the WFC menus
        lobbyActive = false;
        if (controller != nullptr)
            controller->ResetRH1andROOM();
        return;
    }
    if (!isConnected) {
        ApplyDisconnectPenalty();
        return;
    }
    // Losing the room closes every other connection too, so the GP only ends while someone else is still in it
    const u8 localAid = controller->subs[controller->currentSub].localAid;
    for (u8 aid = 0; aid < 12 && disconnectCount >= 4 && lastResultsRace == SectionMgr::sInstance->sectionParams->onlineParams.currentRaceNumber; ++aid) {
        if (aid != localAid && participants[aid].valid && !participants[aid].disconnected) {
            ApplyFinalRating();
            break;
        }
    }
    const u32 groupId = controller->subs[controller->currentSub].groupId;
    if (groupId != 0)
        lobbyGroupId = groupId;
}
static FrameLoadHook EndCompLobbyInMenus(EndCompLobbyWhenFinished);
static RaceFrameHook EndCompLobbyInRace(EndCompLobbyWhenFinished);

void OnMatchmakingSearch() {
    if (System::sInstance->netMgr.region != rejoinRegion)
        rejoinGroupId = 0;
}

bool IsRejoinRoom(u32 groupId, u32 hostPid, int started) {
    if (groupId == rejoinGroupId)
        return true;
    for (u8 aid = 0; aid < 12; ++aid) {
        if (started != 0 && participants[aid].valid && participants[aid].pid == hostPid)
            return true;
    }
    return false;
}

}  // namespace Comp
}  // namespace Pulsar
