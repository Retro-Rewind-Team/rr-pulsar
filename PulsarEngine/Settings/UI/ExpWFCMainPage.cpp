#include <MarioKartWii/UI/Page/Other/GlobeSearch.hpp>
#include <MarioKartWii/UI/Page/Other/Message.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <MarioKartWii/UI/Text/Text.hpp>
#include <Settings/UI/ExpWFCMainPage.hpp>
#include <Settings/UI/SettingsPageSelect.hpp>
#include <Network/UI/OnlineModeSelect.hpp>
#include <Network/Rating/CompRating.hpp>
#include <UI/UI.hpp>
#include <Network/Ranking.hpp>
#include <UI/PlayerCount.hpp>
#include <PulsarSystem.hpp>
#include <Network/ServerDateTime.hpp>
#include <include/c_wchar.h>

namespace Pulsar {
namespace UI {

static wchar_t s_rankDetailsBuffer[512];

static bool IsWeekendMultiplierActive(u8 region) {
    ServerDateTime *dateTime = ServerDateTime::sInstance;
    if (dateTime == nullptr || !dateTime->isValid)
        return false;
    dateTime->Update();
    return dateTime->IsVRMultiplierWeekend() && dateTime->GetCurrentVRMultiplierRegion() == region;
}

static void ApplyVRMultiplierHighlight(PushButton &button, bool hasMultiplier) {
    nw4r::lyt::TextBox *textBox = reinterpret_cast<nw4r::lyt::TextBox *>(button.layout.GetPaneByName("go"));
    if (textBox != nullptr) {
        nw4r::ut::Color color = hasMultiplier ? nw4r::ut::Color(0, 255, 0, 255) : nw4r::ut::Color(255, 255, 255, 255);
        textBox->color1[0] = color;
        textBox->color1[1] = color;
    }
}

static void FormatRatingLabel(float rating, const wchar_t *suffix, wchar_t *buffer, u32 bufferSize) {
    swprintf(buffer, bufferSize, rating >= 100000.0f ? L"%d%ls\uF06D" : L"%d%ls", (int)(rating + 0.5f), suffix);
}

static void SetButtonHidden(PushButton &button, bool hidden) {
    button.isHidden = hidden;
    button.manipulator.inaccessible = hidden;
}

// Expanded WFC main menu. The vanilla worldwide/regional buttons stay loaded because
// the original menu code still expects them to exist.

kmWrite32(0x8064b984, 0x60000000);  // nop the InitControl call in the init func
kmWrite24(0x80899a36, 'PUL');  // 8064ba38
kmWrite24(0x80899a5B, 'PUL');  // 8064ba90

void ExpWFCMain::OnInit() {
    this->InitControlGroup(13);
    WFCMainMenu::OnInit();
    this->AddControl(6, settingsButton, 0);

    this->settingsButton.Load(UI::buttonFolder, "Settings1P", "Settings", 1, 0, false);
    this->settingsButton.buttonId = 5;
    this->settingsButton.SetOnClickHandler(this->onSettingsClick, 0);
    this->settingsButton.SetOnSelectHandler(this->onButtonSelectHandler);

    this->AddControl(7, playerCount, 0);
    ControlLoader loader(&this->playerCount);
    loader.Load(UI::buttonFolder, "PlayerButton", "VRButton", nullptr);

    this->AddControl(8, rankInfo, 0);
    ControlLoader rankLoader(&this->rankInfo);
    rankLoader.Load(UI::buttonFolder, "RankButton", "VRButton", nullptr);

    this->AddControl(9, mainButton, 0);
    this->mainButton.Load(UI::buttonFolder, "MainButton", "ButtonMain", 1, 0, 0);
    this->mainButton.buttonId = 6;
    this->mainButton.SetMessage(BMG_MAIN_MODES);
    this->mainButton.SetOnClickHandler(this->onMainClick, 0);
    this->mainButton.SetOnSelectHandler(this->onButtonSelectHandler);

    this->AddControl(10, otherButton, 0);
    this->otherButton.Load(UI::buttonFolder, "OtherButton", "ButtonOther", 1, 0, 0);
    this->otherButton.buttonId = 7;
    this->otherButton.SetMessage(BMG_OTHER_MODES);
    this->otherButton.SetOnClickHandler(this->onOtherClick, 0);
    this->otherButton.SetOnSelectHandler(this->onButtonSelectHandler);

    this->AddControl(11, battleButton, 0);
    this->battleButton.Load(UI::buttonFolder, "BattleButton", "ButtonBattle", 1, 0, 0);
    this->battleButton.buttonId = 8;
    this->battleButton.SetMessage(BMG_BATTLE_MODES);
    this->battleButton.SetOnClickHandler(this->onBattleClick, 0);
    this->battleButton.SetOnSelectHandler(this->onButtonSelectHandler);

    this->AddControl(12, leaderboardButton, 0);
    this->leaderboardButton.Load(UI::buttonFolder, "Settings1P", "Leaderboard", 1, 0, 0);
    this->leaderboardButton.buttonId = 9;
    this->leaderboardButton.SetMessage(BMG_VR_LEADERBOARD_BUTTON);
    this->leaderboardButton.SetOnClickHandler(this->onLeaderboardClick, 0);
    this->leaderboardButton.SetOnSelectHandler(this->onButtonSelectHandler);

    SetButtonHidden(this->regionalButton, true);
    SetButtonHidden(this->worldwideButton, true);

    this->topSettingsPage = SettingsPageSelect::id;

    this->mainButton.Select(0);

    this->manipulatorManager.SetGlobalHandler(START_PRESS, this->onStartPress, false, false);
}

u32 Pulsar::UI::ExpWFCMain::lastClickedMainMenuButton = 6;
void ExpWFCMain::OnMainButtonClick(PushButton &pushButton, u32 hudSlotId) {
    ExpWFCMain::lastClickedMainMenuButton = 6;  // retros
    this->OnRegionalButtonClick(pushButton, hudSlotId);
}

void ExpWFCMain::OnOtherButtonClick(PushButton &pushButton, u32 hudSlotId) {
    ExpWFCMain::lastClickedMainMenuButton = 7;  // customs
    this->OnRegionalButtonClick(pushButton, hudSlotId);
}

void ExpWFCMain::OnBattleButtonClick(PushButton &pushButton, u32 hudSlotId) {
    ExpWFCMain::lastClickedMainMenuButton = 8;  // battle
    this->OnRegionalButtonClick(pushButton, hudSlotId);
}

void ExpWFCMain::OnSettingsButtonClick(PushButton &pushButton, u32 r5) {
    ExpSection::GetSection()->GetPulPage<SettingsPageSelect>()->SetContext(Settings::SETTINGS_CONTEXT_ONLINE, PAGE_WFC_MAIN);
    ExpSection::GetSection()->GetPulPage<SettingsPanel>()->prevPageId = PAGE_WFC_MAIN;
    this->nextPageId = static_cast<PageId>(this->topSettingsPage);
    this->EndStateAnimated(0, pushButton.GetAnimationFrameSize());
}

// The settings, friends, player count and rank move to the online mode select page when it is available
// The vanilla activation selects the hidden worldwide button when entering forward
void ExpWFCMain::OnActivate() {
    WFCMainMenu::OnActivate();
    if (this->animationDirection == 0)
        this->mainButton.Select(0);
    const bool hasModeSelect = OnlineModeSelect::IsAvailable();
    SetButtonHidden(this->settingsButton, hasModeSelect);
    SetButtonHidden(this->friendsButton, hasModeSelect);
    this->playerCount.isHidden = hasModeSelect;
    this->rankInfo.isHidden = hasModeSelect;

    // Without the friends button the mode buttons take the rows of the online mode select buttons
    if (hasModeSelect) {
        const OnlineModeSelect *modeSelect = ExpSection::GetSection()->GetPulPage<OnlineModeSelect>();
        this->mainButton.positionAndscale[1].position.y = modeSelect->publicButton.positionAndscale[1].position.y;
        this->otherButton.positionAndscale[1].position.y = modeSelect->compButton.positionAndscale[1].position.y;
        this->battleButton.positionAndscale[1].position.y = modeSelect->friendsButton.positionAndscale[1].position.y;
    }
}

void ExpWFCMain::ExtOnBackButtonClick(CtrlMenuBackButton &backButton, u32 hudSlotId) {
    if (!OnlineModeSelect::IsAvailable()) {
        this->OnBackButtonClick(backButton, hudSlotId);
        return;
    }
    this->nextPageId = static_cast<PageId>(OnlineModeSelect::id);
    this->EndStateAnimated(1, backButton.GetAnimationFrameSize());
}

void ExpWFCMain::ExtOnBackPress(u32 hudSlotId) {
    if (!OnlineModeSelect::IsAvailable()) {
        this->OnBackPress(hudSlotId);
        return;
    }
    this->nextPageId = static_cast<PageId>(OnlineModeSelect::id);
    this->EndStateAnimated(1, 0.0f);
}

void ExpWFCMain::OnLeaderboardButtonClick(PushButton &pushButton, u32 hudSlotId) {
    this->nextPageId = static_cast<PageId>(PULPAGE_VRLEADERBOARD);
    this->EndStateAnimated(0, pushButton.GetAnimationFrameSize());
}

void ExpWFCMain::ExtOnStartPress(u32) {
    if (!OnlineModeSelect::IsAvailable())
        ShowRankDetails(*this);
}

void ExpWFCMain::ShowRankDetails(Page &page) {
    Pages::MessageBoxTransparent *messageBox = SectionMgr::sInstance->curSection->Get<Pages::MessageBoxTransparent>();
    if (messageBox == nullptr)
        return;

    s_rankDetailsBuffer[0] = L'\0';
    Ranking::FormatRankDetailsMessage(s_rankDetailsBuffer, sizeof(s_rankDetailsBuffer) / sizeof(s_rankDetailsBuffer[0]));

    Text::Info info;
    info.strings[0] = s_rankDetailsBuffer;
    messageBox->Reset();
    messageBox->SetMessageWindowText(UI::BMG_TEXT, &info);
    page.AddPageLayer(PAGE_MESSAGE_BOX_TRANSPARENT, 0);
}

void ExpWFCMain::ExtOnButtonSelect(PushButton &button, u32 hudSlotId) {
    if (button.buttonId != 5) {
        this->OnButtonSelect(button, hudSlotId);
    }
    if (!OnlineModeSelect::IsAvailable())
        this->bottomText.SetMessage(BMG_RANKING_TEXT, 0);
}

void ExpWFCMain::BeforeControlUpdate() {
    WFCMainMenu::BeforeControlUpdate();
    UpdatePlayerCountAndRank(this->playerCount, this->rankInfo);
}

void ExpWFCMain::UpdatePlayerCountAndRank(LayoutUIControl &playerCount, LayoutUIControl &rankInfo) {
    int totalPlayers;
    PlayerCount::GetNumbersTotal(totalPlayers);

    Text::Info info;
    info.intToPass[0] = totalPlayers;
    playerCount.SetTextBoxMessage("go", BMG_PLAYER_COUNT, &info);

    wchar_t rankBuf[48];
    rankBuf[0] = L'\0';
    Ranking::FormatRankMessage(rankBuf, sizeof(rankBuf) / sizeof(rankBuf[0]));
    Text::Info rankInfoTxt;
    rankInfoTxt.strings[0] = rankBuf;
    rankInfo.SetTextBoxMessage("go", UI::BMG_TEXT, &rankInfoTxt);
    rankInfo.SetPaneVisibility("capsul_null", true);
}

// ExpWFCModeSel
kmWrite32(0x8064c284, 0x38800001);  // distance func

// Backing out of the competitive modes returns to the online mode select page
PageId ExpWFCModeSel::GetNextPage() const {
    if (this->nextPage == PAGE_WFC_MAIN && ExpWFCMain::lastClickedMainMenuButton == ExpWFCMain::compButtonId)
        return static_cast<PageId>(OnlineModeSelect::id);
    return this->nextPage;
}

void ExpWFCModeSel::OnInit() {
    WFCModeSelect::OnInit();
}

u32 Pulsar::UI::ExpWFCModeSel::lastClickedButton = 0;

void ExpWFCModeSel::InitButton(ExpWFCModeSel &self) {
    self.InitControlGroup(13);

    self.AddControl(5, self.ctButton, 0);
    self.ctButton.Load(UI::buttonFolder, "WifiMenuModeSelect", "CTButton", 1, 0, 0);
    self.ctButton.buttonId = ctButtonId;
    self.ctButton.SetMessage(BMG_CT_BUTTON);
    self.ctButton.SetOnClickHandler(self.onModeButtonClickHandler, 0);
    self.ctButton.SetOnSelectHandler(self.onButtonSelectHandler);

    self.AddControl(6, self.regButton, 0);
    self.regButton.Load(UI::buttonFolder, "WifiMenuModeSelect", "RegButton", 1, 0, 0);
    self.regButton.buttonId = regButtonId;
    self.regButton.SetMessage(BMG_REGULAR_BUTTON);
    self.regButton.SetOnClickHandler(self.onModeButtonClickHandler, 0);
    self.regButton.SetOnSelectHandler(self.onButtonSelectHandler);

    self.AddControl(7, self.twoHundredButton, 0);
    self.twoHundredButton.Load(UI::buttonFolder, "WifiMenuModeSelect", "200Button", 1, 0, 0);
    self.twoHundredButton.buttonId = twoHundredButtonId;
    self.twoHundredButton.SetMessage(BMG_200_BUTTON);
    self.twoHundredButton.SetOnClickHandler(self.onModeButtonClickHandler, 0);
    self.twoHundredButton.SetOnSelectHandler(self.onButtonSelectHandler);

    self.AddControl(8, self.ottButton, 0);
    self.ottButton.Load(UI::buttonFolder, "WifiMenuModeSelect", "OTTButton", 1, 0, 0);
    self.ottButton.buttonId = ottButtonId;
    self.ottButton.SetMessage(BMG_OTT_BUTTON);
    self.ottButton.SetOnClickHandler(self.onModeButtonClickHandler, 0);
    self.ottButton.SetOnSelectHandler(self.onButtonSelectHandler);

    self.AddControl(9, self.itemRainButton, 0);
    self.itemRainButton.Load(UI::buttonFolder, "WifiMenuModeSelect", "ItemRainButton", 1, 0, 0);
    self.itemRainButton.buttonId = itemRainButtonId;
    self.itemRainButton.SetMessage(BMG_ITEM_RAIN_BUTTON);
    self.itemRainButton.SetOnClickHandler(self.onModeButtonClickHandler, 0);
    self.itemRainButton.SetOnSelectHandler(self.onButtonSelectHandler);

    self.AddControl(11, self.RRbattleButton, 0);
    self.RRbattleButton.Load(UI::buttonFolder, "WifiMenuModeSelect", "BattleButton", 1, 0, 0);
    self.RRbattleButton.buttonId = RRbattleButtonId;
    self.RRbattleButton.SetMessage(BMG_BATTLE_BUTTON);
    self.RRbattleButton.SetOnClickHandler(self.onModeButtonClickHandler, 0);
    self.RRbattleButton.SetOnSelectHandler(self.onButtonSelectHandler);

    self.AddControl(12, self.RRbattleButtonElim, 0);
    self.RRbattleButtonElim.Load(UI::buttonFolder, "WifiMenuModeSelect", "BattleButtonElim", 1, 0, 0);
    self.RRbattleButtonElim.buttonId = RRbattleButtonIdElim;
    self.RRbattleButtonElim.SetMessage(BMG_BATTLE_BUTTON_ELIM);
    self.RRbattleButtonElim.SetOnClickHandler(self.onModeButtonClickHandler, 0);
    self.RRbattleButtonElim.SetOnSelectHandler(self.onButtonSelectHandler);

    self.AddControl(10, self.vrButton, 0);
    ControlLoader loader(&self.vrButton);
    loader.Load(UI::buttonFolder, "VRButton", "VRButton", nullptr);

    Text::Info info;
    RKSYS::Mgr *rksysMgr = RKSYS::Mgr::sInstance;
    float vr = 0.0f;
    float br = 0.0f;
    if (rksysMgr->curLicenseId >= 0) {
        vr = rksysMgr->licenses[rksysMgr->curLicenseId].vr.points;
        br = rksysMgr->licenses[rksysMgr->curLicenseId].br.points;
    }

    wchar_t buffer[64];
    FormatRatingLabel(vr, L"VR", buffer, sizeof(buffer) / sizeof(buffer[0]));
    info.strings[0] = buffer;

    self.ctButton.SetTextBoxMessage("go", UI::BMG_TEXT, &info);
    self.regButton.SetTextBoxMessage("go", UI::BMG_TEXT, &info);
    self.twoHundredButton.SetTextBoxMessage("go", UI::BMG_TEXT, &info);
    self.ottButton.SetTextBoxMessage("go", UI::BMG_TEXT, &info);
    self.itemRainButton.SetTextBoxMessage("go", UI::BMG_TEXT, &info);

    if (ExpWFCMain::lastClickedMainMenuButton == 8) {
        FormatRatingLabel(br, L"BR", buffer, sizeof(buffer) / sizeof(buffer[0]));
        info.strings[0] = buffer;
        self.RRbattleButton.SetTextBoxMessage("go", UI::BMG_TEXT, &info);
        self.RRbattleButtonElim.SetTextBoxMessage("go", UI::BMG_TEXT, &info);
    } else {
        self.RRbattleButton.SetTextBoxMessage("go", UI::BMG_TEXT, &info);
        self.RRbattleButtonElim.SetTextBoxMessage("go", UI::BMG_TEXT, &info);
    }
}
kmCall(0x8064c294, ExpWFCModeSel::InitButton);

void ExpWFCModeSel::ClearModeContexts() {
    const u32 modeContexts[] = {
        PULSAR_RETROS,
        PULSAR_CTS,
        PULSAR_MODE_OTT,
        PULSAR_200_WW,
        PULSAR_ITEMMODERAIN,
    };

    const u32 numContexts = sizeof(modeContexts) / sizeof(modeContexts[0]);
    for (u32 i = 0; i < numContexts; ++i) {
        u32 context = modeContexts[i];
        System::sInstance->context &= ~(1 << context);
    }
}

void ExpWFCModeSel::OnModeButtonClick(PushButton &modeButton, u32 hudSlotId) {
    const u32 id = modeButton.buttonId;
    ClearModeContexts();

    if (ExpWFCMain::lastClickedMainMenuButton == ExpWFCMain::compButtonId) {
        if (id == ctButtonId)
            System::sInstance->netMgr.region = Network::REGION_COMP_CUSTOM;
        else if (id == regButtonId)
            System::sInstance->netMgr.region = Network::REGION_COMP_VANILLA;
        else
            System::sInstance->netMgr.region = Network::REGION_COMP_RETRO;
    } else if (id == ottButtonId) {
        System::sInstance->netMgr.region = Network::REGION_OTT;
    } else if (id == twoHundredButtonId) {
        System::sInstance->netMgr.region = Network::REGION_200;
    } else if (id == itemRainButtonId) {
        System::sInstance->netMgr.region = Network::REGION_ITEMRAIN;
    } else if (id == ctButtonId) {
        System::sInstance->netMgr.region = Network::REGION_CTS;
    } else if (id == regButtonId) {
        System::sInstance->netMgr.region = Network::REGION_REGS;
    } else if (id == RRbattleButtonId) {
        System::sInstance->netMgr.region = Network::REGION_BATTLE;
        WFCModeSelect::OnModeButtonClick(this->battleButton, hudSlotId);
    } else if (id == RRbattleButtonIdElim) {
        System::sInstance->netMgr.region = Network::REGION_BATTLE_ELIM;
        WFCModeSelect::OnModeButtonClick(this->battleButton, hudSlotId);
    } else {
        System::sInstance->netMgr.region = Network::REGION_RETROS;
    }

    // Update contexts based on the region number
    System::sInstance->UpdateContextWrapper();

    this->lastClickedButton = id;
    WFCModeSelect::OnModeButtonClick(modeButton, hudSlotId);
}

void ExpWFCModeSel::OnActivatePatch() {
    register ExpWFCModeSel *page;
    asm(mr page, r29;);
    register Pages::GlobeSearch *search;
    asm(mr search, r30;);
    const bool isHidden = search->searchType != 1;

    if (isHidden) {
        ClearModeContexts();
        System::sInstance->netMgr.region = Network::REGION_RETROS;
        page->lastClickedButton = 0;
    }

    SetButtonHidden(page->vsButton, isHidden);
    SetButtonHidden(page->ctButton, isHidden);
    SetButtonHidden(page->regButton, isHidden);
    SetButtonHidden(page->twoHundredButton, isHidden);
    SetButtonHidden(page->ottButton, isHidden);
    SetButtonHidden(page->itemRainButton, isHidden);
    SetButtonHidden(page->RRbattleButton, isHidden);
    SetButtonHidden(page->RRbattleButtonElim, isHidden);

    const bool isCompMode = ExpWFCMain::lastClickedMainMenuButton == ExpWFCMain::compButtonId;
    page->vsButton.SetMessage(isCompMode ? BMG_COMP_RETRO_BUTTON : BMG_VS_BUTTON);
    page->ctButton.SetMessage(isCompMode ? BMG_COMP_CUSTOM_BUTTON : BMG_CT_BUTTON);
    page->regButton.SetMessage(isCompMode ? BMG_COMP_VANILLA_BUTTON : BMG_REGULAR_BUTTON);

    if (!isHidden) {
        const bool isMainMode = ExpWFCMain::lastClickedMainMenuButton == 6 || isCompMode;
        const bool isBattleMode = ExpWFCMain::lastClickedMainMenuButton == 8;
        const bool isOtherMode = ExpWFCMain::lastClickedMainMenuButton == 7;

        SetButtonHidden(page->vsButton, isOtherMode || isBattleMode);
        SetButtonHidden(page->ctButton, isOtherMode || isBattleMode);
        SetButtonHidden(page->regButton, isOtherMode || isBattleMode);

        SetButtonHidden(page->ottButton, isMainMode || isBattleMode);
        SetButtonHidden(page->twoHundredButton, isMainMode || isBattleMode);
        SetButtonHidden(page->itemRainButton, isMainMode || isBattleMode);

        SetButtonHidden(page->RRbattleButton, isOtherMode || isMainMode);
        SetButtonHidden(page->RRbattleButtonElim, isOtherMode || isMainMode);
    }

    SetButtonHidden(page->battleButton, true);

    Text::Info info;
    RKSYS::Mgr *rksysMgr = RKSYS::Mgr::sInstance;
    u32 vr = 0;
    u32 br = 0;
    if (rksysMgr->curLicenseId >= 0) {
        RKSYS::LicenseMgr &license = rksysMgr->licenses[rksysMgr->curLicenseId];
        vr = license.vr.points;
        br = license.br.points;
    }
    info.intToPass[0] = vr;
    if (ExpWFCMain::lastClickedMainMenuButton == 8) {
        info.intToPass[0] = br;
    }
    page->vsButton.SetTextBoxMessage("go", BMG_VR_RATING, &info);

    page->nextPage = PAGE_NONE;
    PushButton *button = &page->vsButton;
    PushButton *BTbutton = &page->RRbattleButton;
    PushButton *TWObutton = &page->twoHundredButton;
    u32 bmgId = UI::BMG_RACE_WITH11P;
    page->lastClickedButton = 0;
    const u32 gamemode = Racedata::sInstance->racesScenario.settings.gamemode;

    // Determine which button should be selected based on current context
    if (System::sInstance->IsContext(PULSAR_MODE_OTT) && System::sInstance->IsContext(PULSAR_RETROS)) {
        page->lastClickedButton = ottButtonId;
        button = &page->ottButton;
        bmgId = UI::BMG_OTT_WW_BOTTOM;
    } else if (System::sInstance->IsContext(PULSAR_200_WW) && System::sInstance->IsContext(PULSAR_RETROS)) {
        page->lastClickedButton = twoHundredButtonId;
        button = &page->twoHundredButton;
        bmgId = UI::BMG_200_WW_BOTTOM;
    } else if (System::sInstance->IsContext(PULSAR_ITEMMODERAIN) && System::sInstance->IsContext(PULSAR_RETROS)) {
        page->lastClickedButton = itemRainButtonId;
        button = &page->itemRainButton;
        bmgId = UI::BMG_ITEM_RAIN_WW_BOTTOM;
    } else if (System::sInstance->IsContext(PULSAR_CTS) && !System::sInstance->IsContext(PULSAR_MODE_OTT) && !System::sInstance->IsContext(PULSAR_200_WW)) {
        page->lastClickedButton = ctButtonId;
        button = &page->ctButton;
        bmgId = UI::BMG_RACE_WITH11P;
    } else if (System::sInstance->IsContext(PULSAR_REGS)) {
        page->lastClickedButton = regButtonId;
        button = &page->regButton;
        bmgId = UI::BMG_RACE_WITH11P;
    } else if (System::sInstance->netMgr.region == Network::REGION_BATTLE && gamemode == MODE_PUBLIC_BATTLE) {
        page->lastClickedButton = RRbattleButtonId;
        button = &page->RRbattleButton;
        bmgId = UI::BMG_BATTLE_WW_BOTTOM;
    } else if (System::sInstance->netMgr.region == Network::REGION_BATTLE_ELIM && System::sInstance->IsContext(PULSAR_ELIMINATION)) {
        page->lastClickedButton = RRbattleButtonIdElim;
        button = &page->RRbattleButtonElim;
        bmgId = UI::BMG_BATTLE_WW_BOTTOM_ELIM;
    } else if (page->lastClickedButton == 2) {
        button = &page->battleButton;
        bmgId = UI::BMG_BATTLE_WITH6P;
    }

    page->bottomText.SetMessage(bmgId);
    button->Select(0);
    if (ExpWFCMain::lastClickedMainMenuButton == 8) {
        BTbutton->Select(0);
    } else if (ExpWFCMain::lastClickedMainMenuButton == 7) {
        TWObutton->Select(0);
    } else if (ExpWFCMain::lastClickedMainMenuButton == 6) {
        page->vsButton.Select(0);
    } else if (isCompMode) {
        const u32 region = System::sInstance->netMgr.region;
        PushButton &compButton = region == Network::REGION_COMP_CUSTOM ? page->ctButton : region == Network::REGION_COMP_VANILLA ? page->regButton : page->vsButton;
        compButton.Select(0);
        page->ShowCompRating(compButton.buttonId);
    }
}

// The rating box shows the CR of the hovered competitive mode
void ExpWFCModeSel::ShowCompRating(u32 buttonId) {
    const CompRating::Mode mode = buttonId == ctButtonId ? CompRating::MODE_CUSTOM : buttonId == regButtonId ? CompRating::MODE_VANILLA : CompRating::MODE_RETRO;
    wchar_t buffer[64];
    FormatRatingLabel(CompRating::GetRating(mode), L"CR", buffer, sizeof(buffer) / sizeof(buffer[0]));
    Text::Info info;
    info.strings[0] = buffer;
    this->vrButton.SetTextBoxMessage("go", UI::BMG_TEXT, &info);
}
kmCall(0x8064c5f0, ExpWFCModeSel::OnActivatePatch);

void ExpWFCModeSel::OnModeButtonSelect(PushButton &modeButton, u32 hudSlotId) {
    if (ExpWFCMain::lastClickedMainMenuButton == ExpWFCMain::compButtonId)
        this->ShowCompRating(modeButton.buttonId);
    if (modeButton.buttonId == ottButtonId) {
        this->bottomText.SetMessage(BMG_OTT_WW_BOTTOM);
    } else if (modeButton.buttonId == twoHundredButtonId) {
        this->bottomText.SetMessage(BMG_200_WW_BOTTOM);
    } else if (modeButton.buttonId == itemRainButtonId) {
        this->bottomText.SetMessage(BMG_ITEM_RAIN_WW_BOTTOM);
    } else if (modeButton.buttonId == ctButtonId) {
        this->bottomText.SetMessage(BMG_RACE_WITH11P);
    } else if (modeButton.buttonId == regButtonId) {
        this->bottomText.SetMessage(BMG_RACE_WITH11P);
    } else if (modeButton.buttonId == RRbattleButtonId) {
        this->bottomText.SetMessage(BMG_BATTLE_WW_BOTTOM);
    } else if (modeButton.buttonId == RRbattleButtonIdElim) {
        this->bottomText.SetMessage(BMG_BATTLE_WW_BOTTOM_ELIM);
    }

    else
        WFCModeSelect::OnModeButtonSelect(modeButton, hudSlotId);
}

void ExpWFCModeSel::BeforeControlUpdate() {
    WFCModeSelect::BeforeControlUpdate();

    int numRegulars;
    int RR_numRetro, RR_numCT, RR_numRT;
    int RR_num200cc, RR_numOTT, RR_numIR;
    int BT_numRegulars, BT_numELIM;
    PlayerCount::GetNumbersMain(RR_numRetro, RR_numCT, RR_numRT);
    PlayerCount::GetNumbersOther(RR_num200cc, RR_numOTT, RR_numIR);
    PlayerCount::GetNumbersBT(BT_numRegulars, BT_numELIM);
    PlayerCount::GetNumbersRegular(numRegulars);
    const bool isCompMode = ExpWFCMain::lastClickedMainMenuButton == ExpWFCMain::compButtonId;
    if (isCompMode)
        PlayerCount::GetNumbersComp(RR_numRetro, RR_numCT, RR_numRT);

    Pages::GlobeSearch *globeSearch = SectionMgr::sInstance->curSection->Get<Pages::GlobeSearch>();

    Text::Info info;
    if (globeSearch->searchType == 1) {
        info.intToPass[0] = RR_numIR;
        this->itemRainButton.SetTextBoxMessage("go", Pulsar::UI::BMG_PLAYER_COUNT, &info);

        info.intToPass[0] = RR_numOTT;
        this->ottButton.SetTextBoxMessage("go", Pulsar::UI::BMG_PLAYER_COUNT, &info);

        info.intToPass[0] = RR_num200cc;
        this->twoHundredButton.SetTextBoxMessage("go", Pulsar::UI::BMG_PLAYER_COUNT, &info);

        info.intToPass[0] = RR_numRetro;
        this->vsButton.SetTextBoxMessage("go", Pulsar::UI::BMG_PLAYER_COUNT, &info);

        info.intToPass[0] = RR_numCT;
        this->ctButton.SetTextBoxMessage("go", Pulsar::UI::BMG_PLAYER_COUNT, &info);

        info.intToPass[0] = RR_numRT;
        this->regButton.SetTextBoxMessage("go", Pulsar::UI::BMG_PLAYER_COUNT, &info);

        info.intToPass[0] = BT_numRegulars;
        this->RRbattleButton.SetTextBoxMessage("go", Pulsar::UI::BMG_PLAYER_COUNT, &info);

        info.intToPass[0] = BT_numELIM;
        this->RRbattleButtonElim.SetTextBoxMessage("go", Pulsar::UI::BMG_PLAYER_COUNT, &info);
    } else {
        info.intToPass[0] = numRegulars;
        this->vsButton.SetTextBoxMessage("go", Pulsar::UI::BMG_PLAYER_COUNT, &info);
    }

    RKSYS::Mgr *rksysMgr = RKSYS::Mgr::sInstance;
    float vr = 0.0f;
    float br = 0.0f;
    if (rksysMgr->curLicenseId >= 0) {
        vr = rksysMgr->licenses[rksysMgr->curLicenseId].vr.points;
        br = rksysMgr->licenses[rksysMgr->curLicenseId].br.points;
    }

    wchar_t buffer[64];
    FormatRatingLabel(vr, L"VR", buffer, sizeof(buffer) / sizeof(buffer[0]));
    info.strings[0] = buffer;

    if (!isCompMode)
        this->vrButton.SetTextBoxMessage("go", Pulsar::UI::BMG_TEXT, &info);
    if (ExpWFCMain::lastClickedMainMenuButton == 8) {
        FormatRatingLabel(br, L"BR", buffer, sizeof(buffer) / sizeof(buffer[0]));
        info.strings[0] = buffer;
        this->vrButton.SetTextBoxMessage("go", Pulsar::UI::BMG_TEXT, &info);
    }

    ApplyVRMultiplierHighlight(this->twoHundredButton, IsWeekendMultiplierActive(0x0C));
    ApplyVRMultiplierHighlight(this->ottButton, IsWeekendMultiplierActive(0x0B));
    ApplyVRMultiplierHighlight(this->itemRainButton, IsWeekendMultiplierActive(0x0D));
    ApplyVRMultiplierHighlight(this->ctButton, IsWeekendMultiplierActive(0x14));
    ApplyVRMultiplierHighlight(this->regButton, IsWeekendMultiplierActive(0x15));
}

}  // namespace UI
}  // namespace Pulsar
