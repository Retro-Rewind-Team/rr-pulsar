#include <Network/UI/OnlineModeSelect.hpp>
#include <Network/Worldwide.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <MarioKartWii/UI/Page/Other/WFCConnect.hpp>
#include <Settings/UI/ExpWFCMainPage.hpp>
#include <Settings/UI/SettingsPageSelect.hpp>
#include <Settings/UI/SettingsPanel.hpp>

namespace Pulsar {
namespace UI {

bool OnlineModeSelect::entranceMessageShown;

bool OnlineModeSelect::IsAvailable() {
    if (ExpSection::GetSection()->GetPulPage<OnlineModeSelect>() == nullptr)
        return false;
#ifdef RR_TESTS
    return true;
#else
    const RKSYS::Mgr *rksysMgr = RKSYS::Mgr::sInstance;
    return rksysMgr->curLicenseId >= 0 && rksysMgr->licenses[rksysMgr->curLicenseId].vr.points >= 50000;
#endif
}

void OnlineModeSelect::OnInit() {
    this->InitControlGroup(11);
    WFCMainMenu::OnInit();

    this->AddControl(6, settingsButton, 0);
    this->settingsButton.Load(UI::buttonFolder, "Settings1P", "Settings", 1, 0, false);
    this->settingsButton.buttonId = 5;
    this->settingsButton.SetOnClickHandler(this->onSettingsClick, 0);
    this->settingsButton.SetOnSelectHandler(this->onButtonSelectHandler);

    this->AddControl(7, publicButton, 0);
    this->publicButton.Load(UI::buttonFolder, "OtherButton", "ButtonOther", 1, 0, 0);
    this->publicButton.buttonId = 1;
    this->publicButton.SetMessage(BMG_PUBLIC_MODES);
    this->publicButton.SetOnClickHandler(this->onWorldwideClick, 0);
    this->publicButton.SetOnSelectHandler(this->onButtonSelectHandler);

    this->AddControl(8, compButton, 0);
    this->compButton.Load(UI::buttonFolder, "BattleButton", "ButtonBattle", 1, 0, 0);
    this->compButton.buttonId = 6;
    this->compButton.SetMessage(WW::groups[WW::publicGroupCount].label);
    this->compButton.SetOnClickHandler(this->onCompClick, 0);
    this->compButton.SetOnSelectHandler(this->onButtonSelectHandler);

    this->AddControl(9, playerCount, 0);
    ControlLoader loader(&this->playerCount);
    loader.Load(UI::buttonFolder, "PlayerButton", "VRButton", nullptr);

    this->AddControl(10, rankInfo, 0);
    ControlLoader rankLoader(&this->rankInfo);
    rankLoader.Load(UI::buttonFolder, "RankButton", "VRButton", nullptr);

    this->worldwideButton.isHidden = true;
    this->worldwideButton.manipulator.inaccessible = true;
    this->regionalButton.isHidden = true;
    this->regionalButton.manipulator.inaccessible = true;

    // Align the reused WFC buttons between the title and rank boxes.
    const float rowOffset = (this->friendsButton.positionAndscale[1].position.y - this->compButton.positionAndscale[1].position.y) * 0.6f;
    this->publicButton.positionAndscale[1].position.y -= rowOffset;
    this->compButton.positionAndscale[1].position.y -= rowOffset;
    this->friendsButton.positionAndscale[1].position.y -= rowOffset;

    this->publicButton.Select(0);
    this->manipulatorManager.SetGlobalHandler(START_PRESS, this->onStartPress, false, false);
}

void OnlineModeSelect::BeforeControlUpdate() {
    WFCMainMenu::BeforeControlUpdate();
    ExpWFCMain::UpdatePlayerCountAndRank(this->playerCount, this->rankInfo);
}

void OnlineModeSelect::OnStartPress(u32 hudSlotId) {
    ExpWFCMain::ShowRankDetails(*this);
}

// The vanilla activation selects the hidden worldwide button when entering forward
void OnlineModeSelect::OnActivate() {
    ExpWFCMain::selectedGroup = 0;
    WFCMainMenu::OnActivate();
    if (this->animationDirection == 0)
        this->publicButton.Select(0);
}

void OnlineModeSelect::OnSettingsButtonClick(PushButton &pushButton, u32 hudSlotId) {
    ExpSection::GetSection()->GetPulPage<SettingsPageSelect>()->SetContext(Settings::SETTINGS_CONTEXT_ONLINE, static_cast<PageId>(id));
    ExpSection::GetSection()->GetPulPage<SettingsPanel>()->prevPageId = static_cast<PageId>(id);
    this->nextPageId = static_cast<PageId>(SettingsPageSelect::id);
    this->EndStateAnimated(0, pushButton.GetAnimationFrameSize());
}

void OnlineModeSelect::OnWorldwideButtonClick(PushButton &pushButton, u32 hudSlotId) {
    this->nextPageId = PAGE_WFC_MAIN;
    this->EndStateAnimated(0, pushButton.GetAnimationFrameSize());
}

void OnlineModeSelect::OnCompButtonClick(PushButton &pushButton, u32 hudSlotId) {
    ExpWFCMain::selectedGroup = WW::publicGroupCount;
    this->OnRegionalButtonClick(pushButton, hudSlotId);
    if (!entranceMessageShown) {
        entranceMessageShown = true;
        Pages::MessageBox *messageBox = SectionMgr::sInstance->curSection->Get<Pages::MessageBox>();
        messageBox->Reset();
        messageBox->SetMessageWindowText(BMG_COMPETITIVE_ENTRANCE);
        messageBox->nextPageId = PAGE_WFC_MODE_SELECT;
        this->nextPageId = PAGE_MESSAGEBOX;
    }
}

void OnlineModeSelect::ExtOnButtonSelect(PushButton &pushButton, u32 hudSlotId) {
    if (pushButton.buttonId == 6)
        this->bottomText.SetMessage(BMG_COMP_BOTTOM, 0);
    else
        this->bottomText.SetMessage(BMG_RANKING_TEXT, 0);
}

static PageId AfterLogin(const Pages::WFCConnect *page) {
    const PageId nextPage = page->WFCConnect::GetNextPage();
    if (nextPage == PAGE_WFC_MAIN && OnlineModeSelect::IsAvailable())
        return static_cast<PageId>(OnlineModeSelect::id);
    return nextPage;
}
kmWritePointer(0x808bfab4, AfterLogin);

static PageId AfterFriends(const Pages::WFCFriendsMenu *page) {
    if (page->nextPage == PAGE_WFC_MAIN && OnlineModeSelect::IsAvailable())
        return static_cast<PageId>(OnlineModeSelect::id);
    return page->nextPage;
}
kmWritePointer(0x808bfe5c, AfterFriends);

}  // namespace UI
}  // namespace Pulsar
