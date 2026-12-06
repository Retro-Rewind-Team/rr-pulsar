#include <UI/ExtendedTeamSelect/ExtendedTeamSelect.hpp>
#include <UI/CustomItems/CustomItemPage.hpp>
#include <Race/CustomItems.hpp>
#include <Network/FroomCPUs.hpp>
#include <MarioKartWii/UI/Page/Other/Award.hpp>
#include <MarioKartWii/3D/Model/Awards.hpp>
#include <SlotExpansion/CupsConfig.hpp>
#include <MarioKartWii/UI/Page/Other/FriendRoom.hpp>
#include <RetroRewind.hpp>
#include <core/nw4r/lyt/ArcResourceAccessor.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/RKNet/ROOM.hpp>
#include <MarioKartWii/UI/Page/Leaderboard/GPVSLeaderboardUpdate.hpp>
#include <MarioKartWii/UI/Page/Other/SELECTStageMgr.hpp>
#include <MarioKartWii/UI/Page/Other/VR.hpp>
#include <MarioKartWii/UI/Page/Other/Votes.hpp>
#include <MarioKartWii/UI/Page/Other/WifiVSResults.hpp>
#include <MarioKartWii/UI/Section/Section.hpp>
#include <MarioKartWii/UI/Ctrl/CtrlRace/CtrlRace2DMap.hpp>
#include <MarioKartWii/UI/Ctrl/CtrlRace/CtrlRaceBalloon.hpp>
#include <MarioKartWii/UI/Ctrl/CtrlRace/CtrlRaceRankNum.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <Race/CustomCharacters.hpp>
#include <Race/CustomCharacterVoice.hpp>
#include <Gamemodes/KO/KOMgr.hpp>
#include <MarioKartWii/GlobalFunctions.hpp>
#include <UI/UI.hpp>
#include <Network/PacketExpansion.hpp>
#include <runtimeWrite.hpp>
#include <GlobalFunction.hpp>
#include <Network/Comp/CompMode.hpp>

namespace Pulsar {
namespace UI {

kmRuntimeUse(0x80553c94);
void Racedata_InitRace(Racedata *racedata) {
    register u32 returnAddress;
    asm(mflr returnAddress;);
    const GameMode raceMode = racedata->menusScenario.settings.gamemode;
    if (IsOnlineMode(raceMode))
        FroomCPUs::PrepareRace(racedata->menusScenario);
    racedata->InitRace();

    const RacedataSettings &settings = racedata->menusScenario.settings;
    if (IsOfflineRoom() && (settings.modeFlags & 1)) {
        racedata->racesScenario.settings.modeFlags &= ~1;
        racedata->racesScenario.settings.engineClass = CC_100;
    }
    const bool isFroom = IsFriendRoom();
    const GameMode mode = racedata->racesScenario.settings.gamemode;
    const bool isBattle = IsBattleMode(mode);
    if (isFroom && !isBattle && System::sInstance->IsContext(PULSAR_MIRRORMODE)) {
        racedata->racesScenario.settings.modeFlags |= 1;
    }
    if (settings.gamemode == MODE_VS_RACE && (settings.modeFlags & ExtendedTeamManager::TEAM_MODE_FLAG) && ExtendedTeamManager::IsActivated()) {
        ExtendedTeamManager::sInstance->ConfigureOfflineTeams();
        racedata->racesScenario.settings.modeFlags &= ~ExtendedTeamManager::TEAM_MODE_FLAG;
    }
    if (returnAddress == kmRuntimeAddr(0x80553c94)) {
        Race::RandomizeCPUCharacterTables(racedata->racesScenario);
        Race::ResetVoiceAssignments();
    }
    // KO spectators already imported slots through SELECT
    const System *system = System::sInstance;
    const bool isKOSpectator = system->IsContext(PULSAR_MODE_KO) && system->koMgr->isSpectating;
    if (racedata->racesScenario.settings.gametype == GAMETYPE_ONLINE_SPECTATOR && !isKOSpectator)
        Network::ImportSpectatorCharacterSlots(racedata->racesScenario);
}

kmCall(0x80530878, Racedata_InitRace);
kmCall(0x80530ef4, Racedata_InitRace);
kmCall(0x80553c90, Racedata_InitRace);
kmCall(0x80554ab0, Racedata_InitRace);

static bool IsExtendedTeamVSSelected() {
    const RacedataSettings &settings = Racedata::sInstance->menusScenario.settings;
    return settings.gamemode == MODE_VS_RACE && (settings.modeFlags & ExtendedTeamManager::TEAM_MODE_FLAG);
}

static const u8 PLAYER_SLOTS = 12;

static ExtendedTeamID GetTeam(u8 player) {
    return ExtendedTeamManager::sInstance->GetPlayerTeam(player);
}

static bool IsRacer(const RacedataScenario &scenario, u8 player) {
    return scenario.players[player].playerType != PLAYER_NONE;
}

static u32 GetTeamScore(const RacedataScenario &scenario, ExtendedTeamID team) {
    u32 score = 0;
    for (u8 player = 0; player < PLAYER_SLOTS; ++player) {
        if (IsRacer(scenario, player) && GetTeam(player) == team) {
            score += scenario.players[player].score;
        }
    }
    return score;
}

static u8 GetTeamPlace(const RacedataScenario &scenario, ExtendedTeamID team) {
    const u32 score = GetTeamScore(scenario, team);
    u8 place = 1;
    for (u8 other = 0; other < TEAM_COUNT; ++other) {
        if (GetTeamScore(scenario, static_cast<ExtendedTeamID>(other)) > score) {
            ++place;
        }
    }
    return place;
}

static bool IsRankedAhead(const RacedataScenario &scenario, u8 player, u8 other) {
    const ExtendedTeamID team = GetTeam(player);
    const ExtendedTeamID otherTeam = GetTeam(other);
    if (team != otherTeam) {
        const u32 teamScore = GetTeamScore(scenario, team);
        const u32 otherTeamScore = GetTeamScore(scenario, otherTeam);
        return teamScore > otherTeamScore || (teamScore == otherTeamScore && team < otherTeam);
    }
    const u16 score = scenario.players[player].score;
    const u16 otherScore = scenario.players[other].score;
    return score > otherScore || (score == otherScore && player < other);
}

static void RankPlayersByTeam(RacedataScenario &scenario) {
    for (u8 player = 0; player < PLAYER_SLOTS; ++player) {
        if (!IsRacer(scenario, player)) {
            continue;
        }
        u8 rank = 1;
        for (u8 other = 0; other < PLAYER_SLOTS; ++other) {
            if (IsRacer(scenario, other) && IsRankedAhead(scenario, other, player)) {
                ++rank;
            }
        }
        scenario.players[player].gpRank = rank;
    }
}

static bool IsAtRank(const RacedataScenario &scenario, u8 player, u8 rank) {
    return IsRacer(scenario, player) && scenario.players[player].gpRank == rank;
}

static ExtendedTeamID GetBestLocalTeam(const RacedataScenario &scenario) {
    for (u8 rank = 1; rank <= PLAYER_SLOTS; ++rank) {
        for (u8 player = 0; player < PLAYER_SLOTS; ++player) {
            if (IsAtRank(scenario, player, rank) && scenario.players[player].playerType == PLAYER_REAL_LOCAL) {
                return GetTeam(player);
            }
        }
    }
    return TEAM_COUNT;
}

static ExtendedTeamID GetWinningTeam(const RacedataScenario &scenario) {
    for (u8 player = 0; player < PLAYER_SLOTS; ++player) {
        if (IsAtRank(scenario, player, 1)) {
            return GetTeam(player);
        }
    }
    return TEAM_COUNT;
}

static bool IsOnlyWinner(const RacedataScenario &scenario, ExtendedTeamID team) {
    const u32 score = GetTeamScore(scenario, team);
    for (u8 other = 0; other < TEAM_COUNT; ++other) {
        if (other != team && GetTeamScore(scenario, static_cast<ExtendedTeamID>(other)) >= score) {
            return false;
        }
    }
    return true;
}

static void SetAwardCourse(RacedataSettings &settings, bool isWin) {
    settings.courseId = isWin ? WINNING_DEMO : LOSING_DEMO;
    settings.gametype = isWin ? GAMETYPE_VS_WIN : GAMETYPE_LOSS;
    CupsConfig::sInstance->SetWinning(static_cast<PulsarId>(settings.courseId));
}

static void AddCeremonyDrivers(Racedata *racedata, ExtendedTeamID team, bool isLocal, u8 &driver) {
    const RacedataScenario &results = racedata->awardScenario;
    for (u8 rank = 1; rank <= PLAYER_SLOTS; ++rank) {
        for (u8 player = 0; player < PLAYER_SLOTS; ++player) {
            const RacedataPlayer &result = results.players[player];
            if (!IsAtRank(results, player, rank) || GetTeam(player) != team || (result.playerType == PLAYER_REAL_LOCAL) != isLocal) {
                continue;
            }
            RacedataPlayer &ceremonyDriver = racedata->menusScenario.players[driver];
            ++driver;
            ceremonyDriver.characterId = result.characterId;
            ceremonyDriver.kartId = result.kartId;
            ceremonyDriver.playerType = PLAYER_CPU;
            ceremonyDriver.prevFinishPos = driver;
            ceremonyDriver.gpRank = driver;
            ceremonyDriver.mii = result.mii;
        }
    }
}

static void SetCeremonyDrivers(Racedata *racedata) {
    const ExtendedTeamID shownTeam = GetBestLocalTeam(racedata->awardScenario);
    u8 driver = 0;
    AddCeremonyDrivers(racedata, shownTeam, true, driver);
    AddCeremonyDrivers(racedata, shownTeam, false, driver);
    for (; driver < PLAYER_SLOTS; ++driver) {
        racedata->menusScenario.players[driver].playerType = PLAYER_NONE;
    }
}

void Racedata_InitAwards(Racedata *racedata) {
    RacedataSettings &settings = racedata->menusScenario.settings;
    const bool isTeamVS = racedata->racesScenario.settings.gamemode == MODE_VS_RACE && (settings.modeFlags & ExtendedTeamManager::TEAM_MODE_FLAG);
    if (!isTeamVS) {
        racedata->InitAwards();
        return;
    }
    RankPlayersByTeam(racedata->menusScenario);
    SetAwardCourse(settings, IsOnlyWinner(racedata->menusScenario, GetBestLocalTeam(racedata->menusScenario)));
    settings.modeFlags &= ~ExtendedTeamManager::TEAM_MODE_FLAG;
    racedata->InitAwards();
    SetCeremonyDrivers(racedata);
    Racedata_InitRace(racedata);
    settings.modeFlags |= ExtendedTeamManager::TEAM_MODE_FLAG;
}
kmCall(0x80553c78, Racedata_InitAwards);

static bool IsTeamVSAward() {
    return SectionMgr::sInstance->curSection->sectionId == SECTION_VS_RACE_AWARD && (Racedata::sInstance->menusScenario.settings.modeFlags & ExtendedTeamManager::TEAM_MODE_FLAG);
}

static void SetMaterialTeamColor(nw4r::lyt::Material *mat, ExtendedTeamID team) {
    u8 r, g, b;
    ExtendedTeamSelect::GetTeamColor(team, r, g, b);
    for (int i = 0; i < 2; i++) {
        mat->tevColours[i].r = r;
        mat->tevColours[i].g = g;
        mat->tevColours[i].b = b;
        mat->tevColours[i].a = 255;
    }
}

enum AwardResultItemAnimation {
    AWARD_ANIM_PLAYER_COLOR = 3,
    AWARD_ANIM_TEAM_COLOR = 4
};
static const u32 AWARD_PLAYER_COLOR_RED = 4;
static const u32 AWARD_TEAM_COLOR_RED = 1;

static void SetAwardItemTeamColor(Pages::AwardDemoResultItem &item, bool isLocalPlayer, ExtendedTeamID team) {
    if (isLocalPlayer) {
        item.animator.GetAnimationGroupById(AWARD_ANIM_PLAYER_COLOR).PlayAnimationAtFrame(AWARD_PLAYER_COLOR_RED, 0.0f);
    } else {
        item.animator.GetAnimationGroupById(AWARD_ANIM_TEAM_COLOR).PlayAnimationAtFrame(AWARD_TEAM_COLOR_RED, 0.0f);
    }
    nw4r::lyt::Material *mat = item.layout.GetPaneByName(isLocalPlayer ? "p_color_r" : "team_color_c")->GetMaterial();
    SetMaterialTeamColor(mat, team);
    UnbindRLMC(mat);
}

void AwardResults_PrepareResultItems(Pages::AwardResults *_this) {
    _this->PrepareResultItems();
    if (!IsTeamVSAward()) {
        return;
    }
    const RacedataScenario &scenario = Racedata::sInstance->awardScenario;
    for (u8 player = 0; player < PLAYER_SLOTS; ++player) {
        if (!IsRacer(scenario, player)) {
            continue;
        }
        const RacedataPlayer &result = scenario.players[player];
        Pages::AwardDemoResultItem &item = _this->demoResultItems[result.gpRank - 1];
        item.SetTextBoxMessage("position", GetPositionBMGId(GetTeamPlace(scenario, GetTeam(player))));
        SetAwardItemTeamColor(item, result.playerType == PLAYER_REAL_LOCAL, GetTeam(player));
    }
}
kmCall(0x805bc5f4, AwardResults_PrepareResultItems);

void AwardResults_PrepareCongratulations(Pages::AwardResults *_this) {
    _this->PrepareCongratulations();
    if (!IsTeamVSAward()) {
        return;
    }
    const RacedataScenario &scenario = Racedata::sInstance->awardScenario;
    const ExtendedTeamID winner = GetWinningTeam(scenario);
    Text::Info info;
    info.bmgToPass[0] = BMG_EXTENDEDTEAMS_TEAM_NAME + ExtendedTeamSelect::GetTeamColorId(winner);
    _this->congratulations.SetMessage(BMG_EXTENDEDTEAMS_WINNER + !IsOnlyWinner(scenario, winner), &info);
}
kmCall(0x805bc5ec, AwardResults_PrepareCongratulations);

void AwardsMgr_Init(AwardsMgr *awardsMgr) {
    if (!IsTeamVSAward()) {
        awardsMgr->Init();
        return;
    }
    RacedataScenario &results = Racedata::sInstance->awardScenario;
    const ExtendedTeamID winner = GetWinningTeam(results);
    for (u8 player = 0; player < PLAYER_SLOTS; ++player) {
        results.players[player].team = GetTeam(player) == winner ? ::TEAM_RED : ::TEAM_BLUE;
    }
    SectionParams *params = SectionMgr::sInstance->sectionParams;
    const Team lastWinningTeam = params->lastBattleWinningTeam;
    params->lastBattleWinningTeam = ::TEAM_RED;
    results.settings.modeFlags |= ExtendedTeamManager::TEAM_MODE_FLAG;
    awardsMgr->Init();
    results.settings.modeFlags &= ~ExtendedTeamManager::TEAM_MODE_FLAG;
    params->lastBattleWinningTeam = lastWinningTeam;
}
kmBranch(0x8078d81c, AwardsMgr_Init);

kmRuntimeUse(0x8084ffc8);
void VSTeamsView_AssignTeams(Pages::Menu *_this) {
    if (!IsExtendedTeamVSSelected()) {
        reinterpret_cast<void (*)(Pages::Menu *)> kmRuntimeAddr(0x8084ffc8)(_this);
    }
}
kmCall(0x8083e528, VSTeamsView_AssignTeams);

void CharacterSelect_LoadNextPage(Pages::Menu *_this, PageId pageId, float delay) {
    if (pageId == PAGE_VS_TEAMS_VIEW && IsExtendedTeamVSSelected())
        pageId = PAGE_KART_SELECT;
    _this->LoadNextPageWithDelayById(pageId, delay);
}
kmCall(0x8083e54c, CharacterSelect_LoadNextPage);

void PrepareOnlinePages(Pages::FriendRoomWaiting *_this) {
    _this->StartRoom();

    Pages::FriendRoomManager *friendRoomManager = SectionMgr::sInstance->curSection->Get<Pages::FriendRoomManager>();

    if (friendRoomManager) {
        RKNet::Controller *controller = RKNet::Controller::sInstance;
        if (controller) {
            RKNet::StatusData &status = controller->localStatusData;
            const bool isHost = IsFriendRoomHost();
            const u32 mode = friendRoomManager->startedGameMode;
            const bool isBattle = mode >= 2;

            if (isHost) {
                status.status = isBattle ? RKNet::FRIEND_STATUS_FROOM_BATTLE_HOST : RKNet::FRIEND_STATUS_FROOM_VS_HOST;
            } else {
                status.status = isBattle ? RKNet::FRIEND_STATUS_FROOM_BATTLE_NON_HOST : RKNet::FRIEND_STATUS_FROOM_VS_NON_HOST;
            }
            controller->UpdateStatusDatas();
        }
    }
    PageId nextPageId = PAGE_CHARACTER_SELECT;
    if (System::sInstance->IsContext(PULSAR_EXTENDEDTEAMS) && (friendRoomManager->startedGameMode == 0 || friendRoomManager->startedGameMode == 2 || friendRoomManager->startedGameMode == 3)) {
        _this->countdown.SetInitial(86400.0f);
        nextPageId = static_cast<PageId>(PULPAGE_EXTENDEDTEAMSELECT);
    }

    if (Race::GetEffectiveCustomItemsBitfield() != Race::ALL_CUSTOM_ITEMS && !CustomItemPage::ShouldSkipFriendRoomPreview()) {
        ExpSection::GetSection()->GetPulPage<CustomItemPage>()->StartFriendRoomPreview(nextPageId);
        nextPageId = static_cast<PageId>(CustomItemPage::id);
    }

    _this->AddPageLayer(nextPageId, 0);
}
kmWriteNop(0x805de76c);  // Remove the call that opens the character selection screen
kmCall(0x805dddb0, PrepareOnlinePages);

// This function is called when the host presses one of the start button in the Friend Room
// The "Team VS" message is kept as-is here so BeforeROOMSend can detect an Extended Team VS start;
// it is remapped to a "Regular VS" message there and in RemapAndStoreSentMessage,
// because only the regular VS UIs are patched for this mode
//
// Keep pkt as a raw word here; this hook works on the packed ROOM message value.
void SetBroadcastROOMPacket(RKNet::ROOMHandler *_this, u32 pkt) {
    u8 messageType = (pkt >> 24) & 0xFF;
    u16 message = (pkt >> 8) & 0xFFFF;
    u8 messageSequence = pkt & 0xFF;

    RKNet::Controller *controller = RKNet::Controller::sInstance;
    RKNet::ControllerSub *sub = &controller->subs[controller->currentSub];

    UI::ExtendedTeamSelect *extendedTeamSelect = SectionMgr::sInstance->curSection->Get<UI::ExtendedTeamSelect>();
    Pages::FriendRoomManager *friendRoomBackPage = SectionMgr::sInstance->curSection->Get<Pages::FriendRoomManager>();
    // Reset once when the host starts the room, before the per-peer ROOM exports.
    FroomCPUs::roster.count = 0;
    pkt = (messageType << 24) | (message << 8) | messageSequence;
    for (int i = 0; i < 12; ++i) {
        if (i != sub->localAid) {
            _this->toSendPackets[i] = *(RKNet::ROOMPacket *)&pkt;
        }
    }

    friendRoomBackPage->networkManager.lastSentPacket = *(RKNet::ROOMPacket *)&pkt;
}

kmCall(0x805dce34, SetBroadcastROOMPacket);

void RecvRoomPacket(UnkFriendRoomManager *_this, u8 playerId, u8 myAid, RKNet::ROOMPacket &packet) {
    if (packet.messageType == ExtendedTeamManager::MSG_TYPE_START_RACE) {
        UI::ExtendedTeamManager::sInstance->SetStatusExternal(ExtendedTeamManager::STATUS_DONE);
    }

    _this->HandleROOMPacket(playerId, myAid, packet);
}
kmCall(0x805db1dc, RecvRoomPacket);

void VotingVRPage_SetControlState(Pages::VR *_this, u32 idx, u32 playerId, Team team, u32 type, bool isLocalPlayer) {
    _this->FillVRControl(idx, playerId, team, type, isLocalPlayer);
    // Competitive rooms show the CR with its own label
    if (Comp::IsCompModeActive()) {
        Pages::SELECTStageMgr *selectStageMgr = SectionMgr::sInstance->curSection->Get<Pages::SELECTStageMgr>();
        Text::Info info;
        info.intToPass[0] = Comp::GetPlayerRating(selectStageMgr->infos[playerId].aid);
        LayoutUIControl &control = _this->vrControls[idx];
        control.SetTextBoxMessage("point_2", 0x13f1, &info);
        control.SetTextBoxMessage("point_sha_2", 0x13f1, &info);
        control.SetTextBoxMessage("pts_2", BMG_COMP_CR);
        control.SetTextBoxMessage("pts_sha_2", BMG_COMP_CR);
    }
    if (ExtendedTeamManager::IsActivated()) {
        Pages::SELECTStageMgr *selectStageMgr = SectionMgr::sInstance->curSection->Get<Pages::SELECTStageMgr>();
        u8 aid = selectStageMgr->infos[idx].aid;
        u8 playerIdOnConsole = selectStageMgr->infos[idx].hudSlotid;

        ExtendedTeamSelect::ChangeVRButtonColors(_this->vrControls[idx], ExtendedTeamManager::sInstance->GetPlayerTeamByAID(aid, playerIdOnConsole));
    }
}

kmCall(0x8064aa78, VotingVRPage_SetControlState);
kmCall(0x8064a9f0, VotingVRPage_SetControlState);

bool PageVote_FillVoteControl(Pages::Vote *_this, u32 playerId) {
    bool res = _this->FillVoteControl(playerId);
    if (ExtendedTeamManager::IsActivated() && res) {
        Pages::SELECTStageMgr *selectStageMgr = SectionMgr::sInstance->curSection->Get<Pages::SELECTStageMgr>();
        u8 aid = selectStageMgr->infos[playerId].aid;
        u8 playerIdOnConsole = selectStageMgr->infos[playerId].hudSlotid;

        VoteControl &control = _this->votes[_this->lastHandledVote - 1];
        control.animator.GetAnimationGroupById(3).PlayAnimationAtFrame(2, 0.0f);
        ExtendedTeamSelect::ChangeVRButtonColors(control, ExtendedTeamManager::sInstance->GetPlayerTeamByAID(aid, playerIdOnConsole));
    }

    return res;
}

kmCall(0x80643b3c, PageVote_FillVoteControl);

void SELECTStageMgr_PrepareRace(Pages::SELECTStageMgr *_this) {
    _this->PrepareRace();
    memset(Race::racePlayerSlots, 0, sizeof(Race::racePlayerSlots));
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const Network::ExpSELECTHandler &handler = Network::ExpSELECTHandler::Get();
    for (u32 player = 0; player < 12; ++player) {
        if (Racedata::sInstance->menusScenario.players[player].playerType != PLAYER_REAL_ONLINE)
            continue;
        const u8 aid = controller->aidsBelongingToPlayerIds[player];
        const bool isGuest = player > 0 && controller->aidsBelongingToPlayerIds[player - 1] == aid;
        Race::racePlayerSlots[player] = handler.receivedPackets[aid].reserved >> (isGuest ? 0 : 8);
    }
    Comp::OnPrepareRace();
    if (ExtendedTeamManager::IsActivated()) {
        ExtendedTeamManager::sInstance->VotePageSync();
    }
}

kmCall(0x80643ce8, SELECTStageMgr_PrepareRace);

void CtrlRace2DMapCharacter_CalcTransform(CtrlRace2DMapCharacter *_this, const Vec3 &kartPosition, Vec2 &dest, u32 r6) {
    _this->CalculatePosition(kartPosition, dest, r6);
    RacedataScenario &menuScenario = Racedata::sInstance->menusScenario;
    RKNet::Controller *controller = RKNet::Controller::sInstance;
    if (ExtendedTeamManager::IsActivated()) {
        ExtendedTeamID selfTeams[2] = {TEAM_COUNT, TEAM_COUNT};
        for (int i = 0; i < menuScenario.playerCount; i++) {
            if (menuScenario.players[i].playerType == PLAYER_REAL_LOCAL && menuScenario.players[i].hudSlotId == 0) {
                selfTeams[0] = ExtendedTeamManager::sInstance->GetPlayerTeam(i);
                if (IsFriendRoom()) {
                    RKNet::ControllerSub &currentSub = controller->subs[controller->currentSub];
                    selfTeams[0] = ExtendedTeamManager::sInstance->GetPlayerTeamByAID(currentSub.localAid, 0);
                }
            } else if (menuScenario.players[i].playerType == PLAYER_REAL_LOCAL && menuScenario.players[i].hudSlotId == 1) {
                selfTeams[1] = ExtendedTeamManager::sInstance->GetPlayerTeam(i);
                if (IsFriendRoom()) {
                    RKNet::ControllerSub &currentSub = controller->subs[controller->currentSub];
                    selfTeams[1] = ExtendedTeamManager::sInstance->GetPlayerTeamByAID(currentSub.localAid, 1);
                }
            }
        }

        ExtendedTeamID playerTeam = ExtendedTeamManager::sInstance->GetPlayerTeam(_this->playerId);
        if (playerTeam == selfTeams[0] || playerTeam == selfTeams[1]) {
            u8 r, g, b;
            ExtendedTeamSelect::GetTeamColor(ExtendedTeamManager::sInstance->GetPlayerTeam(_this->playerId), r, g, b);

            _this->SetPaneVisibility("chara_shadow_0_0", true);
            _this->SetPaneVisibility("chara_shadow_0_1", true);
            nw4r::lyt::Material *mat1 = _this->layout.GetPaneByName("chara_shadow_0_0")->GetMaterial();
            nw4r::lyt::Material *mat2 = _this->layout.GetPaneByName("chara_shadow_0_1")->GetMaterial();

            for (int i = 0; i < 2; i++) {
                mat1->tevColours[i].r = mat2->tevColours[i].r = r;
                mat1->tevColours[i].g = mat2->tevColours[i].g = g;
                mat1->tevColours[i].b = mat2->tevColours[i].b = b;
                mat1->tevColours[i].a = mat2->tevColours[i].a = 255;
            }

            _this->charaPane->alpha = 255;
            _this->charaShadow0Pane->alpha = 255;
            _this->charaShadow1Pane->alpha = 255;

            _this->zIdx = 20;
            _this->pane->trans.z = 20.0;
        }
    }
}

void CtrlRace2DMapCharacter_PlayAnimationAtFrameAndDisable(AnimationGroup *_this, u32 id, float frame) {
    if (ExtendedTeamManager::IsActivated()) {
        _this->isActive = false;
    } else {
        _this->PlayAnimationAtFrameAndDisable(id, frame);
    }
}

kmCall(0x807eb308, CtrlRace2DMapCharacter_CalcTransform);
kmCall(0x807eaf1c, CtrlRace2DMapCharacter_PlayAnimationAtFrameAndDisable);
kmCall(0x807eb9d4, CtrlRace2DMapCharacter_PlayAnimationAtFrameAndDisable);

void CtrlRaceNameBalloon_refresh(CtrlRaceNameBalloon *_this, u8 playerId) {
    _this->UpdateInfo(playerId);
    if (ExtendedTeamManager::IsActivated()) {
        u8 r, g, b;
        ExtendedTeamSelect::GetTeamColor(ExtendedTeamManager::sInstance->GetPlayerTeam(playerId), r, g, b);
        nw4r::lyt::TextBox *characterName = (nw4r::lyt::TextBox *)_this->layout.GetPaneByName("chara_name");
        nw4r::lyt::Material *mat = characterName->GetMaterial();

        characterName->color1[0] = nw4r::ut::Color(r, g, b, 255);

        mat->tevColours[1].r = 255;
        mat->tevColours[1].g = 255;
        mat->tevColours[1].b = 255;

        if (static_cast<Pulsar::ExtendedTeamsLine>(Pulsar::Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_EXTENDEDTEAMSLINE)) == Pulsar::EXTENDEDTEAMS_LINE_TEAM) {
            for (int i = 0; i < 4; i++) {
                _this->layout.GetPaneByName("line")->SetVtxColor(i, nw4r::ut::Color(r, g, b, 255));
            }
        }
    }
}

void CtrlRaceNameBalloon_PlayAnimationAtFrameAndDisable(AnimationGroup *_this, u32 id, float frame) {
    if (ExtendedTeamManager::IsActivated()) {
        _this->isActive = false;
    } else {
        _this->PlayAnimationAtFrameAndDisable(id, frame);
    }
}

kmCall(0x807f0c48, CtrlRaceNameBalloon_refresh);
kmCall(0x807f00f8, CtrlRaceNameBalloon_PlayAnimationAtFrameAndDisable);
kmCall(0x807efe5c, CtrlRaceNameBalloon_PlayAnimationAtFrameAndDisable);

void GPVSLeaderboardUpdate_hookSetupEntries(Pages::GPVSLeaderboardUpdate *_this) {
    _this->FillRows();
    if (_this->pageId == PAGE_GPVS_LEADERBOARD_UPDATE && ExtendedTeamManager::IsActivated()) {
        for (u8 i = 0; i < _this->GetRowCount(); i++) {
            u8 playerId = Raceinfo::sInstance->playerIdInEachPosition[i];
            CtrlRaceResult *result = _this->results[i];

            nw4r::lyt::Material *mat;
            nw4r::lyt::Pane *pane;
            if (Racedata::sInstance->racesScenario.players[playerId].playerType == PLAYER_REAL_LOCAL) {
                pane = result->layout.GetPaneByName("select_base");
                mat = pane->GetMaterial();
                pane->alpha = 255;
            } else {
                pane = result->layout.GetPaneByName("team_color_c");
                mat = pane->GetMaterial();
                pane->alpha = 200;
            }

            pane->flag |= 1;

            u8 r, g, b;
            ExtendedTeamSelect::GetTeamColor(ExtendedTeamManager::sInstance->GetPlayerTeam(playerId), r, g, b);
            for (int i = 0; i < 2; i++) {
                mat->tevColours[i].r = r;
                mat->tevColours[i].g = g;
                mat->tevColours[i].b = b;
                mat->tevColours[i].a = 255;
            }
        }
    }
}

kmCall(0x8085bfc8, GPVSLeaderboardUpdate_hookSetupEntries);

void CtrlRaceResult_InitPatchAnimation(AnimationGroup *_this, u32 id, float frame) {
    if (ExtendedTeamManager::IsActivated()) {
        _this->isActive = false;
    } else {
        _this->PlayAnimationAtFrame(id, frame);
    }
}

void CtrlRaceResult_CalcSkipAnimation(AnimationGroup *_this, u32 id, float frame) {
    if (!ExtendedTeamManager::IsActivated()) {
        _this->PlayAnimationAtFrame(id, frame);
    }
}

kmCall(0x807f6318, CtrlRaceResult_CalcSkipAnimation);
kmCall(0x807f6410, CtrlRaceResult_CalcSkipAnimation);
kmCall(0x807f63a4, CtrlRaceResult_CalcSkipAnimation);
kmCall(0x807f4f74, CtrlRaceResult_InitPatchAnimation);
kmCall(0x807f4f8c, CtrlRaceResult_InitPatchAnimation);

void WifiAwardResultItem_fillPlayerResult(Pages::WifiAwardResultItem *_this, u8 playerIdx, bool isTeamVS, int localPlayerCount) {
    _this->FillResult(playerIdx, isTeamVS, localPlayerCount);

    // Competitive GPs show the new CR and its change instead of the GP points
    if (Comp::HasFinalRatings() && playerIdx < 12) {
        // The panes are sized for the GP points, so the text gets squeezed to fit when it is set. They grow to the left
        // from their right edge before the text is set, the page fills its rows once per activation.
        const char *panes[2] = {"point", "pts"};
        for (u32 i = 0; i < 2; ++i) {
            nw4r::lyt::Pane *pane = _this->layout.GetPaneByName(panes[i]);
            const float extra = pane->size.x;
            pane->size.x += extra;
            pane->trans.x -= extra * (1.0f - static_cast<float>(pane->origin % 3) * 0.5f);
        }
        nw4r::lyt::Pane *point = _this->layout.GetPaneByName("point");
        point->scale.x *= 0.85f;
        point->scale.z *= 0.85f;
        // The smaller name moves left into the gap after the Mii icon so it stays clear of the wider rating
        nw4r::lyt::Pane *name = _this->layout.GetPaneByName("mii_name");
        name->scale.x *= 0.8f;
        name->scale.z *= 0.8f;
        name->trans.x -= name->size.x * 0.15f;

        const u8 aid = RKNet::Controller::sInstance->aidsBelongingToPlayerIds[playerIdx];
        Text::Info info;
        info.intToPass[0] = Comp::GetNewRating(aid);
        _this->SetTextBoxMessage("point", 0x522, &info);
        wchar_t change[16];
        swprintf(change, 16, L"%+d", Comp::GetRatingChange(aid));
        Text::Info changeInfo;
        changeInfo.strings[0] = change;
        _this->SetTextBoxMessage("pts", BMG_TEXT, &changeInfo);
    }

    if (FroomCPUs::IsCPU(playerIdx)) {
        const CharacterId character = Racedata::sInstance->racesScenario.players[playerIdx].characterId;
        _this->SetPicturePane("chara_icon", GetCharacterIconPaneName(character));
        _this->SetPicturePane("chara_icon_sha", GetCharacterIconPaneName(character));
        Race::LoadCustomCharacterIcon(character, Race::GetPlayerCustomCharacterSlot(playerIdx, character), _this->layout.GetPaneByName("chara_icon"), _this->layout.GetPaneByName("chara_icon_sha"));
        _this->SetTextBoxMessage("mii_name", GetCharacterNameBMGId(character, true, playerIdx));
    }

    if (ExtendedTeamManager::IsActivated()) {
        nw4r::lyt::Pane *pane, *pane2 = nullptr;
        nw4r::lyt::Material *mat;

        if (Racedata::sInstance->racesScenario.players[playerIdx].playerType == PLAYER_REAL_LOCAL) {
            pane = _this->layout.GetPaneByName("p_color_r");
            pane2 = _this->layout.GetPaneByName("p_color_null");
            mat = pane->GetMaterial();

            _this->SetPaneVisibility("team_color_c", false);
            _this->SetPaneVisibility("p_color_null", true);
        } else {
            pane = _this->layout.GetPaneByName("team_color_c");
            mat = pane->GetMaterial();

            _this->SetPaneVisibility("p_color_r", false);
            _this->SetPaneVisibility("p_color_null", false);
        }

        u8 r, g, b;
        ExtendedTeamSelect::GetTeamColor(ExtendedTeamManager::sInstance->GetPlayerTeam(playerIdx), r, g, b);
        for (int i = 0; i < 2; i++) {
            mat->tevColours[i].r = r;
            mat->tevColours[i].g = g;
            mat->tevColours[i].b = b;
            mat->tevColours[i].a = 255;
        }

        pane->alpha = 255;
        pane->flag |= 1;

        if (pane2) {
            pane2->alpha = 255;
            pane2->flag |= 1;
        }
    }
}

kmCall(0x806466f4, WifiAwardResultItem_fillPlayerResult);
kmCall(0x80646728, WifiAwardResultItem_fillPlayerResult);

void WiFiVSResults_InitPatchAnimation(AnimationGroup *_this, u32 id, float frame) {
    if (ExtendedTeamManager::IsActivated()) {
        _this->isActive = false;
    } else {
        _this->PlayAnimationAtFrame(id, frame);
    }
}

void WiFiVSResults_CalcSkipAnimation(AnimationGroup *_this, u32 id, float frame) {
    if (!ExtendedTeamManager::IsActivated()) {
        _this->PlayAnimationAtFrame(id, frame);
    }
}

struct TeamScore {
    ExtendedTeamID team;
    int score;
    bool present;

    TeamScore() : team(TEAM_COUNT), score(0), present(false) {
    }
    TeamScore(ExtendedTeamID team) : team(team), score(0), present(false) {
    }
};

static int sort_by_score(const void *a, const void *b) {
    return ((TeamScore *)b)->score - ((TeamScore *)a)->score;
}

void WiFiVSResults_setCongratulationText(Pages::WiFiVSResults *_this) {
    _this->SetCongratulationUIAndSound();

    if (ExtendedTeamManager::IsActivated()) {
        RacedataScenario &scenario = Racedata::sInstance->menusScenario;

        int teamCount = 0;
        TeamScore scores[TEAM_COUNT];
        for (int i = 0; i < TEAM_COUNT; i++) {
            scores[i].team = (ExtendedTeamID)i;
        }

        for (int i = 0; i < scenario.playerCount; i++) {
            ExtendedTeamID team = ExtendedTeamManager::sInstance->GetPlayerTeam(i);
            if (team >= TEAM_COUNT)
                continue;
            if (!scores[team].present) {
                teamCount++;
                scores[team].present = true;
            }

            scores[team].score += scenario.players[i].score + Comp::GetDisconnectPoints(RKNet::Controller::sInstance->aidsBelongingToPlayerIds[i]);
        }
        for (int i = 0; i < TEAM_COUNT; i++) {
            if (scores[i].present)
                scores[i].score += Comp::GetMissingTeamScore(i);
        }

        qsort(scores, TEAM_COUNT, sizeof(TeamScore), sort_by_score);

        Text::Info info;
        info.bmgToPass[0] = BMG_EXTENDEDTEAMS_TEAM_NAME + scores[0].team;

        _this->congratulations.SetMessage(BMG_EXTENDEDTEAMS_WINNER + (scores[0].score == scores[1].score), &info);
    }
}

kmCall(0x80646128, WiFiVSResults_setCongratulationText);

kmCall(0x80645fe0, WiFiVSResults_InitPatchAnimation);
kmCall(0x80645ff8, WiFiVSResults_InitPatchAnimation);
kmCall(0x80646010, WiFiVSResults_InitPatchAnimation);
kmCall(0x80645a8c, WiFiVSResults_CalcSkipAnimation);
kmCall(0x80645a74, WiFiVSResults_CalcSkipAnimation);
kmCall(0x80645a58, WiFiVSResults_CalcSkipAnimation);
kmCall(0x80645a38, WiFiVSResults_CalcSkipAnimation);
kmCall(0x80645b0c, WiFiVSResults_CalcSkipAnimation);
kmCall(0x80645b28, WiFiVSResults_CalcSkipAnimation);
kmCall(0x80645b74, WiFiVSResults_CalcSkipAnimation);
kmCall(0x80645bac, WiFiVSResults_CalcSkipAnimation);

}  // namespace UI
}  // namespace Pulsar
