#include <kamek.hpp>
#include <runtimeWrite.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/UI/Page/Page.hpp>
#include <MarioKartWii/UI/Ctrl/UIControl.hpp>
#include <MarioKartWii/Input/InputManager.hpp>
#include <MarioKartWii/UI/Section/Section.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <Network/Rating/ServersideRating.hpp>
#include <Network/Comp/CompMode.hpp>
#include <MarioKartWii/Audio/RSARPlayer.hpp>
#include <MarioKartWii/System/Identifiers.hpp>
#include <MarioKartWii/UI/Page/RaceMenu/RaceMenu.hpp>
#include <hooks.hpp>
#include <GlobalFunction.hpp>

namespace Pulsar {
namespace UI {

static Page *GetActiveOnlinePausePage(Section *section) {
    if (section == nullptr)
        return nullptr;

    Page *pausePage = section->pages[PAGE_VS_RACE_PAUSE_MENU];
    if (pausePage && pausePage->currentState != STATE_DEACTIVATED)
        return pausePage;

    pausePage = section->pages[PAGE_BATTLE_PAUSE_MENU];
    if (pausePage && pausePage->currentState != STATE_DEACTIVATED)
        return pausePage;

    return nullptr;
}

// Allow pausing online in RaceHUD::initInputs
kmWrite32(0x808567d4, 0x60000000);

kmRuntimeUse(0x8051e85c);
void SetInputPaused(bool paused) {
    Input::Manager *input = Input::Manager::sInstance;
    if (input) {
        input->isPaused = paused;
        for (int i = 0; i < 4; i++) {
            input->realControllerHolders[i].blockInputs = paused;
            if (paused) {
                reinterpret_cast<void (*)(Input::State *)>(kmRuntimeAddr(0x8051e85c))(&input->realControllerHolders[i].inputStates[0]);
            }
        }
    }
}

// Prevent race freeze when pausing online
kmRuntimeUse(0x809c4680);
void SetRaceHUDVisibility(bool visible) {
    Page *raceHUD = *reinterpret_cast<Page **>(kmRuntimeAddr(0x809c4680));
    if (!raceHUD)
        return;

    // ControlGroup is at page + 0x24
    // controlArray is at group + 0x0
    // controlCount is at group + 0x10
    u8 *groupPtr = reinterpret_cast<u8 *>(raceHUD) + 0x24;
    UIControl **controlArray = *reinterpret_cast<UIControl ***>(groupPtr + 0x0);
    u32 controlCount = *reinterpret_cast<u32 *>(groupPtr + 0x10);

    if (controlArray) {
        for (u32 i = 0; i < controlCount; ++i) {
            UIControl *ctrl = controlArray[i];
            if (ctrl) {
                ctrl->isHidden = !visible;
            }
        }
    }
}

// Add Pause Pages to online sections
void AddOnlinePausePages() {
    SetInputPaused(false);  // Reset pause state on section load
    Section *section = SectionMgr::sInstance->curSection;
    SectionId sid = section->sectionId;

    // Online Race Sections (including Live View)
    if (sid == SECTION_P1_WIFI_VS || sid == SECTION_P2_WIFI_VS || sid == SECTION_P1_WIFI_FRIEND_VS || sid == SECTION_P1_WIFI_FRIEND_TEAMVS || sid == SECTION_P2_WIFI_FRIEND_VS
      || sid == SECTION_P2_WIFI_FRIEND_TEAMVS || sid == SECTION_P1_WIFI_VS_LIVEVIEW || sid == SECTION_P2_WIFI_VS_LIVEVIEW) {
        section->CreateAndInitPage(PAGE_VS_RACE_PAUSE_MENU);
        section->CreateAndInitPage(PAGE_QUIT_CONFIRMATION);
    }
    // Online Battle Sections (including Live View)
    else if (sid == SECTION_P1_WIFI_BT || sid == SECTION_P2_WIFI_BT || sid == SECTION_P1_WIFI_FRIEND_BALLOON || sid == SECTION_P1_WIFI_FRIEND_COIN || sid == SECTION_P2_WIFI_FRIEND_BALLOON
      || sid == SECTION_P2_WIFI_FRIEND_COIN || sid == SECTION_P1_WIFI_BT_LIVEVIEW || sid == SECTION_P2_WIFI_BT_LIVEVIEW) {
        section->CreateAndInitPage(PAGE_BATTLE_PAUSE_MENU);
        section->CreateAndInitPage(PAGE_QUIT_CONFIRMATION);
    }
}
static SectionLoadHook AddOnlinePausePagesHook(AddOnlinePausePages);

// NOP ScheduleDisconnection in RaceMenuPage::onButtonFront
kmWrite32(0x8085a2a4, 0x60000000);
kmWrite32(0x8085b774, 0x60000000);

// Disconnect from WFC entirely when confirming Quit from the Quit Confirmation page in online modes.
kmRuntimeUse(0x80715ff0);
static void OnOnlineQuitConfirm_DisconnectAndStopSound(void *sceneSoundManager) {
    const Racedata *racedata = Racedata::sInstance;
    if (racedata) {
        const GameMode mode = racedata->menusScenario.settings.gamemode;
        if (IsOnlineMode(mode)) {
            SectionMgr *sectionMgr = SectionMgr::sInstance;
            bool isLiveView = false;
            if (sectionMgr && sectionMgr->curSection) {
                SectionId sid = sectionMgr->curSection->sectionId;
                isLiveView = (sid == SECTION_P1_WIFI_VS_LIVEVIEW || sid == SECTION_P2_WIFI_VS_LIVEVIEW || sid == SECTION_P1_WIFI_BT_LIVEVIEW || sid == SECTION_P2_WIFI_BT_LIVEVIEW);
            }

            if (Comp::IsCompLobbyActive() && !isLiveView) {
                Comp::ApplyDisconnectPenalty();
            } else if (mode == MODE_PUBLIC_VS && !isLiveView) {
                RKSYS::Mgr *rksys = RKSYS::Mgr::sInstance;
                if (rksys) {
                    RKSYS::LicenseMgr &license = rksys->licenses[rksys->curLicenseId];
                    license.vr.points -= 210;
                    Network::ReportRating(license.vr.points, license.br.points);
                }
            }

            if (sectionMgr && sectionMgr->curSection) {
                sectionMgr->curSection->ScheduleDisconnection();
            }
        }
    }
    reinterpret_cast<void (*)(void *)>(kmRuntimeAddr(0x80715ff0))(sceneSoundManager);
}
kmCall(0x8085a2d0, OnOnlineQuitConfirm_DisconnectAndStopSound);

// The default quit-confirmation cancel path restores the previous page.
// For online pause, cancel should dismiss the whole pause stack instead.
static void CloseOnlineQuitConfirmation(Pages::RaceMenu *page, PageId nextPage) {
    if (page && page->pageId == PAGE_QUIT_CONFIRMATION && (Racedata::sInstance != nullptr && IsOnlineMode(Racedata::sInstance->menusScenario.settings.gamemode))) {
        Section *section = SectionMgr::sInstance ? SectionMgr::sInstance->curSection : 0;
        Page *pausePage = GetActiveOnlinePausePage(section);

        // Online quit confirmation should dismiss the full pause stack instead of resuming the pause page.
        if (pausePage && pausePage != page && pausePage->currentState != STATE_DEACTIVATED) {
            pausePage->EndStateAnimated(1, 0.0f);
        }
        page->SetNextPage(static_cast<PageId>(-1));

        Pages::RacePauseMgr *pauseMgr = Pages::RacePauseMgr::sInstance;
        if (pauseMgr)
            pauseMgr->RequestUnpause();
        else {
            SetRaceHUDVisibility(true);
            SetInputPaused(false);
        }
        return;
    }

    page->SetNextPage(nextPage);
}
kmCall(0x8085bbc8, CloseOnlineQuitConfirmation);

void OnlineHUDVisibilityHook() {
    if (Racedata::sInstance != nullptr && IsOnlineMode(Racedata::sInstance->menusScenario.settings.gamemode)) {
        const Raceinfo *raceInfo = Raceinfo::sInstance;
        if (raceInfo && raceInfo->IsAtLeastStage(RACESTAGE_IS_FINISHING)) {
            Section *section = 0;
            if (SectionMgr::sInstance)
                section = SectionMgr::sInstance->curSection;
            if (section) {
                // If the player finishes while paused, the underlying race UI can transition/dispose.
                // Force-close pause layers to prevent stale pages from being updated during section layer processing.
                Page *vsPause = section->pages[PAGE_VS_RACE_PAUSE_MENU];
                Page *btPause = section->pages[PAGE_BATTLE_PAUSE_MENU];
                Page *quitConf = section->pages[PAGE_QUIT_CONFIRMATION];
                if (vsPause && vsPause->currentState != STATE_DEACTIVATED)
                    vsPause->EndState();
                if (btPause && btPause->currentState != STATE_DEACTIVATED)
                    btPause->EndState();
                if (quitConf && quitConf->currentState != STATE_DEACTIVATED)
                    quitConf->EndState();
            }

            // Always release input pause at race finish and restore music volume
            SetInputPaused(false);
            return;
        }

        Input::Manager *input = Input::Manager::sInstance;
        if (input && input->isPaused) {
            Section *section = SectionMgr::sInstance->curSection;
            bool isPauseOpen = false;

            // Check if pause menu or quit confirmation is open
            Page *vsPause = section->pages[PAGE_VS_RACE_PAUSE_MENU];
            Page *btPause = section->pages[PAGE_BATTLE_PAUSE_MENU];
            Page *quitConf = section->pages[PAGE_QUIT_CONFIRMATION];

            if ((vsPause && vsPause->currentState != STATE_DEACTIVATED) || (btPause && btPause->currentState != STATE_DEACTIVATED) || (quitConf && quitConf->currentState != STATE_DEACTIVATED)) {
                isPauseOpen = true;
            }

            if (!isPauseOpen) {
                SetInputPaused(false);
                SetRaceHUDVisibility(true);
            } else {
                SetRaceHUDVisibility(false);
            }
        }
    }
}
static RaceFrameHook OnlineHUDVisibility(OnlineHUDVisibilityHook);

kmRuntimeUse(0x808600dc);
void OnlinePauseControl(void *r3) {
    if (Racedata::sInstance != nullptr && IsOnlineMode(Racedata::sInstance->menusScenario.settings.gamemode)) {
        const Raceinfo *raceInfo = Raceinfo::sInstance;
        if (raceInfo && raceInfo->IsAtLeastStage(RACESTAGE_RACE)) {
            SetRaceHUDVisibility(false);
            SetInputPaused(true);
            // Play pause sound effect and reduce music volume
            Audio::RSARPlayer::PlaySoundById(SOUND_ID_PAUSE, 0, 0);
            Audio::RaceRSARPlayer *rsarPlayer = static_cast<Audio::RaceRSARPlayer *>(Audio::RSARPlayer::sInstance);
            if (rsarPlayer) {
                rsarPlayer->SetFullVolume();
            }
        }
        return;
    }
    reinterpret_cast<void (*)(void *)>(kmRuntimeAddr(0x808600dc))(r3);
}
kmCall(0x80856b38, OnlinePauseControl);

kmRuntimeUse(0x80860100);
void OnlineUnpauseControl(void *r3) {
    if (Racedata::sInstance != nullptr && IsOnlineMode(Racedata::sInstance->menusScenario.settings.gamemode)) {
        const Raceinfo *raceInfo = Raceinfo::sInstance;
        if (raceInfo && raceInfo->IsAtLeastStage(RACESTAGE_IS_FINISHING)) {
            // Race is ending; ensure we don't keep any pause state alive.
            SetInputPaused(false);
            return;
        }
        SetRaceHUDVisibility(true);
        SetInputPaused(false);
        // Play resume sound effect and restore music volume
        Audio::RSARPlayer::PlaySoundById(SOUND_ID_RESUME, 0, 0);
        Audio::RaceRSARPlayer *rsarPlayer = static_cast<Audio::RaceRSARPlayer *>(Audio::RSARPlayer::sInstance);
        if (rsarPlayer) {
            rsarPlayer->HalveVolume();
        }
        return;
    }
    reinterpret_cast<void (*)(void *)>(kmRuntimeAddr(0x80860100))(r3);
}
kmCall(0x8085a080, OnlineUnpauseControl);
kmCall(0x8085a0dc, OnlineUnpauseControl);
kmCall(0x8085a200, OnlineUnpauseControl);
kmCall(0x8085a260, OnlineUnpauseControl);

int GetOnlineVSPausePageId() {
    const Raceinfo *raceInfo = Raceinfo::sInstance;
    if (raceInfo && !raceInfo->IsAtLeastStage(RACESTAGE_RACE)) {
        return -1;
    }
    return PAGE_VS_RACE_PAUSE_MENU;
}

int GetOnlineBTPausePageId() {
    const Raceinfo *raceInfo = Raceinfo::sInstance;
    if (raceInfo && !raceInfo->IsAtLeastStage(RACESTAGE_RACE)) {
        return -1;
    }
    return PAGE_BATTLE_PAUSE_MENU;
}

kmBranch(0x806335b8, GetOnlineVSPausePageId);
kmBranch(0x806337f8, GetOnlineVSPausePageId);
kmBranch(0x80633768, GetOnlineVSPausePageId);
kmBranch(0x80633948, GetOnlineBTPausePageId);
kmBranch(0x80633888, GetOnlineBTPausePageId);
kmBranch(0x806336d8, GetOnlineVSPausePageId);
kmBranch(0x80633648, GetOnlineVSPausePageId);

}  // namespace UI
}  // namespace Pulsar
