#include <MarioKartWii/UI/Page/Other/GlobeSearch.hpp>
#include <MarioKartWii/UI/Page/Other/Message.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <MarioKartWii/UI/Text/Text.hpp>
#include <Settings/UI/ExpWFCMainPage.hpp>
#include <Settings/UI/SettingsPageSelect.hpp>
#include <Network/UI/OnlineModeSelect.hpp>
#include <UI/UI.hpp>
#include <Network/Ranking.hpp>
#include <Network/Rating/RatingMulti.hpp>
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
    this->checkMultiplierOnEntry = true;
    Network::RefreshMenuMultiplier();
    this->InitControlGroup(10 + WW::groupSlotCount);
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

    for (u32 i = 0; i < WW::groupSlotCount; ++i) {
        PushButton &button = groupButtons[i];
        const WW::Slot &slot = WW::groupSlots[i];
        AddControl(9 + i, button, 0);
        button.Load(UI::buttonFolder, slot.layout, slot.variant, 1, 0, false);
        button.buttonId = 6 + i;
        button.SetOnClickHandler(onGroupClick, 0);
        button.SetOnSelectHandler(onButtonSelectHandler);
    }
    if (WW::publicGroupCount > WW::groupSlotCount) {
        manipulatorManager.SetGlobalHandler(LEFT_PRESS, left, false, false);
        manipulatorManager.SetGlobalHandler(RIGHT_PRESS, right, false, false);
    }
    AddControl(9 + WW::groupSlotCount, leaderboardButton, 0);
    this->leaderboardButton.Load(UI::buttonFolder, "Settings1P", "Leaderboard", 1, 0, 0);
    this->leaderboardButton.buttonId = 9;
    this->leaderboardButton.SetMessage(BMG_VR_LEADERBOARD_BUTTON);
    this->leaderboardButton.SetOnClickHandler(this->onLeaderboardClick, 0);
    this->leaderboardButton.SetOnSelectHandler(this->onButtonSelectHandler);

    SetButtonHidden(this->regionalButton, true);
    SetButtonHidden(this->worldwideButton, true);

    this->topSettingsPage = SettingsPageSelect::id;

    ShowGroups(selectedGroup < WW::publicGroupCount ? selectedGroup / WW::groupSlotCount : 0);

    this->manipulatorManager.SetGlobalHandler(START_PRESS, this->onStartPress, false, false);
}

u32 ExpWFCMain::selectedGroup = 0;

void ExpWFCMain::ShowGroups(u32 page) {
    groupPage = page;
    for (u32 i = 0; i < WW::groupSlotCount; ++i) {
        const u32 index = page * WW::groupSlotCount + i;
        SetButtonHidden(groupButtons[i], index >= WW::publicGroupCount);
        if (index < WW::publicGroupCount)
            groupButtons[i].SetMessage(WW::groups[index].label);
    }
    groupButtons[0].Select(0);
}

void ExpWFCMain::PreviousGroups(u32) {
    ShowGroups(groupPage ? groupPage - 1 : (WW::publicGroupCount - 1) / WW::groupSlotCount);
}

void ExpWFCMain::NextGroups(u32) {
    ShowGroups((groupPage + 1) * WW::groupSlotCount < WW::publicGroupCount ? groupPage + 1 : 0);
}

void ExpWFCMain::ChooseGroup(PushButton &button, u32 hudSlot) {
    selectedGroup = groupPage * WW::groupSlotCount + button.buttonId - 6;
    OnRegionalButtonClick(button, hudSlot);
}

void ExpWFCMain::OnSettingsButtonClick(PushButton &pushButton, u32 r5) {
    ExpSection::GetSection()->GetPulPage<SettingsPageSelect>()->SetContext(Settings::SETTINGS_CONTEXT_ONLINE, PAGE_WFC_MAIN);
    ExpSection::GetSection()->GetPulPage<SettingsPanel>()->prevPageId = PAGE_WFC_MAIN;
    this->nextPageId = static_cast<PageId>(this->topSettingsPage);
    this->EndStateAnimated(0, pushButton.GetAnimationFrameSize());
}

void ExpWFCMain::OnActivate() {
    WFCMainMenu::OnActivate();
    if (this->animationDirection == 0)
        groupButtons[0].Select(0);
    const bool hasModeSelect = OnlineModeSelect::IsAvailable();
    SetButtonHidden(this->settingsButton, hasModeSelect);
    SetButtonHidden(this->friendsButton, hasModeSelect);
    this->playerCount.isHidden = hasModeSelect;
    this->rankInfo.isHidden = hasModeSelect;

    // Without the friends button the mode buttons take the rows of the online mode select buttons
    if (hasModeSelect) {
        const OnlineModeSelect *modeSelect = ExpSection::GetSection()->GetPulPage<OnlineModeSelect>();
        const PushButton *rows[] = {&modeSelect->publicButton, &modeSelect->compButton, &modeSelect->friendsButton};
        for (u32 i = 0; i < WW::groupSlotCount; ++i) groupButtons[i].positionAndscale[1].position.y = rows[i]->positionAndscale[1].position.y;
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

static int DisplayedVRMultiplier(float multiplier, bool weekend) {
    return static_cast<int>(Network::CalculateRatingMultiplier(multiplier, weekend) * 1000.0f + 0.5f);
}

static void FormatVRMultiplier(wchar_t *text, int thousandths) {
    if (thousandths % 1000 == 0) {
        swprintf(text, 8, L"%dx", thousandths / 1000);
    } else {
        swprintf(text, 8, L"%d.%03d", thousandths / 1000, thousandths % 1000);
        int end = 5;
        while (text[end - 1] == L'0') --end;
        text[end] = L'x';
        text[end + 1] = L'\0';
    }
}

static void ShowVRMultiplier(ExpWFCMain &page) {
    static int lastGlobal;
    static int lastWeekend;
    static u8 lastRegion = WW::noRegion;
    const ServerDateTime &date = *ServerDateTime::sInstance;
    u8 region = lastRegion;
    if (date.isValid)
        region = date.GetCurrentVRMultiplierRegion();

    const float multiplier = Network::menuMultiplier;
    const int global = multiplier > 1.0f ? DisplayedVRMultiplier(multiplier, false) : 0;
    const int weekend = region != WW::noRegion ? DisplayedVRMultiplier(multiplier, true) : 0;
    if (lastGlobal == global && lastWeekend == weekend && lastRegion == region)
        return;

    Pages::MessageBoxTransparent *box = SectionMgr::sInstance->curSection->Get<Pages::MessageBoxTransparent>();
    if (box == nullptr)
        return;

    Text::Info info;
    u32 bmgId = BMG_VR_BONUS_ENDED;
    wchar_t rate[8], weekendRate[8];
    if (global) {
        FormatVRMultiplier(rate, global);
        info.strings[0] = rate;
        bmgId = BMG_VR_MULTIPLIER;
    }
    if (const WW::Mode *mode = WW::Find(region)) {
        info.bmgToPass[0] = mode->label;
        FormatVRMultiplier(weekendRate, weekend);
        info.strings[1] = weekendRate;
        bmgId = global ? BMG_VR_MULTIPLIER_WEEKEND : BMG_VR_WEEKEND;
    }

    box->Reset();
    box->SetMessageWindowText(bmgId, &info);
    page.AddPageLayer(PAGE_MESSAGE_BOX_TRANSPARENT, 0);
    lastGlobal = global;
    lastWeekend = weekend;
    lastRegion = region;
}

void ExpWFCMain::BeforeControlUpdate() {
    WFCMainMenu::BeforeControlUpdate();

    if (this->checkMultiplierOnEntry && this->currentState == STATE_ACTIVE && !this->updateState && SectionMgr::sInstance->curSection->GetTopLayerPage() == this) {
        this->checkMultiplierOnEntry = false;
        ShowVRMultiplier(*this);
    }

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

PageId ExpWFCModeSel::GetNextPage() const {
    if (nextPage == PAGE_WFC_MAIN && ExpWFCMain::selectedGroup == WW::publicGroupCount)
        return static_cast<PageId>(OnlineModeSelect::id);
    return nextPage;
}

void ExpWFCModeSel::OnInit() {
    WFCModeSelect::OnInit();
    manipulatorManager.SetGlobalHandler(LEFT_PRESS, left, false, false);
    manipulatorManager.SetGlobalHandler(RIGHT_PRESS, right, false, false);
}

void ExpWFCModeSel::InitButton(ExpWFCModeSel &self) {
    self.InitControlGroup(6 + WW::modeSlotCount);
    if (WW::modeSlotCount)
        self.buttons = new PushButton[WW::modeSlotCount];
    for (u32 i = 0; i < WW::modeSlotCount; ++i) {
        PushButton &button = self.buttons[i];
        const WW::Slot &slot = WW::modeSlots[i];
        self.AddControl(5 + i, button, 0);
        button.Load(UI::buttonFolder, slot.layout, slot.variant, 1, 0, false);
        button.SetOnClickHandler(self.onModeButtonClickHandler, 0);
        button.SetOnSelectHandler(self.onButtonSelectHandler);
        SetButtonHidden(button, true);
    }
    self.AddControl(5 + WW::modeSlotCount, self.vrButton, 0);
    ControlLoader loader(&self.vrButton);
    loader.Load(UI::buttonFolder, "VRButton", "VRButton", nullptr);
}
kmCall(0x8064c294, ExpWFCModeSel::InitButton);

void ExpWFCModeSel::ClearModeContexts() {
    System &system = *System::sInstance;
    system.netMgr.launchRegion = WW::noRegion;
    system.netMgr.region = WW::defaultRegion;
    system.context &= ~((1u << PULSAR_RETROS) | (1u << PULSAR_CTS) | (1u << PULSAR_REGS) | (1u << PULSAR_MODE_OTT) | (1u << PULSAR_200_WW) | (1u << PULSAR_ELIMINATION) | (1u << PULSAR_FFA));
    system.context2 &= ~((1u << PULSAR_ITEMMODERAIN) | (1u << PULSAR_ITEMMODESTORM));
}

PushButton &ExpWFCModeSel::Button(u32 slot) {
    const u32 index = WW::groups[ExpWFCMain::selectedGroup].slots[slot];
    return index ? buttons[index - 1] : vsButton;
}

void ExpWFCModeSel::ShowModes(u32 page, u32 slot) {
    modePage = page;
    const WW::Group &group = WW::groups[ExpWFCMain::selectedGroup];
    SetButtonHidden(vsButton, true);
    SetButtonHidden(battleButton, true);
    for (u32 i = 0; i < WW::modeSlotCount; ++i) SetButtonHidden(buttons[i], true);
    if (!active)
        return;
    for (u32 i = 0; i < group.slotCount; ++i) {
        const u32 index = page * group.slotCount + i;
        if (index >= group.count)
            break;
        PushButton &button = Button(i);
        button.buttonId = group.first + index;
        button.SetMessage(WW::modes[button.buttonId].label);
        SetButtonHidden(button, false);
    }
    PushButton &selected = Button(slot);
    selectedMode = selected.buttonId;
    selected.Select(0);
    bottomText.SetMessage(WW::modes[selectedMode].description);
}

void ExpWFCModeSel::PreviousModes(u32) {
    const WW::Group &group = WW::groups[ExpWFCMain::selectedGroup];
    if (active && group.count > group.slotCount)
        ShowModes(modePage ? modePage - 1 : (group.count - 1) / group.slotCount);
}

void ExpWFCModeSel::NextModes(u32) {
    const WW::Group &group = WW::groups[ExpWFCMain::selectedGroup];
    if (active && group.count > group.slotCount)
        ShowModes((modePage + 1) * group.slotCount < group.count ? modePage + 1 : 0);
}

void ExpWFCModeSel::ActivateModes() {
    register ExpWFCModeSel *page;
    asm(mr page, r29;);
    register Pages::GlobeSearch *search;
    asm(mr search, r30;);
    page->nextPage = PAGE_NONE;
    page->active = search->searchType == 1;
    if (!page->active)
        ClearModeContexts();
    if (page->active && ExpWFCMain::selectedGroup == WW::publicGroupCount) {
        const WW::Group &group = WW::groups[ExpWFCMain::selectedGroup];
        const WW::Mode *mode = WW::Find(System::sInstance->netMgr.region);
        if (!mode || !mode->IsCompetitive())
            mode = WW::Find(WW::compDefaultRegion);
        const u32 index = mode - &WW::modes[group.first];
        page->ShowModes(index / group.slotCount, index % group.slotCount);
    } else {
        page->ShowModes(0);
    }
}
kmCall(0x8064c5f0, ExpWFCModeSel::ActivateModes);

void ExpWFCModeSel::OnModeButtonSelect(PushButton &button, u32 hudSlot) {
    if (active && button.buttonId < WW::modeCount) {
        selectedMode = button.buttonId;
        bottomText.SetMessage(WW::modes[button.buttonId].description);
    } else
        WFCModeSelect::OnModeButtonSelect(button, hudSlot);
}

void ExpWFCModeSel::OnModeButtonClick(PushButton &button, u32 hudSlot) {
    if (!active || button.buttonId >= WW::modeCount)
        return;
    const WW::Mode &mode = WW::modes[button.buttonId];
    ClearModeContexts();
    System::sInstance->netMgr.region = mode.region;
    System::sInstance->UpdateContextWrapper();
    // The original handler dispatches VS and battle by button ID.
    const u32 index = button.buttonId;
    button.buttonId = mode.battle ? 2 : 1;
    WFCModeSelect::OnModeButtonClick(button, hudSlot);
    button.buttonId = index;
}

void ExpWFCModeSel::BeforeControlUpdate() {
    WFCModeSelect::BeforeControlUpdate();
    if (!active)
        return;
    const WW::Group &group = WW::groups[ExpWFCMain::selectedGroup];
    Text::Info info;
    for (u32 i = 0; i < group.slotCount && modePage * group.slotCount + i < group.count; ++i) {
        PushButton &button = Button(i);
        const WW::Mode &mode = WW::modes[button.buttonId];
        info.intToPass[0] = PlayerCount::GetOnline(mode.region);
        button.SetTextBoxMessage("go", BMG_PLAYER_COUNT, &info);
        ApplyVRMultiplierHighlight(button, IsWeekendMultiplierActive(mode.region));
    }
    RKSYS::Mgr *mgr = RKSYS::Mgr::sInstance;
    const WW::Mode &selected = WW::modes[selectedMode];
    float points = 0;
    if (mgr->curLicenseId >= 0) {
        RKSYS::LicenseMgr &license = mgr->licenses[mgr->curLicenseId];
        points = selected.IsCompetitive() ? CompRating::GetRating(selected.cr) : selected.useBR ? license.br.points : license.vr.points;
    }
    wchar_t buffer[64];
    FormatRatingLabel(points, selected.IsCompetitive() ? L"CR" : selected.useBR ? L"BR" : L"VR", buffer, 64);
    info.strings[0] = buffer;
    vrButton.SetTextBoxMessage("go", UI::BMG_TEXT, &info);
}

}  // namespace UI
}  // namespace Pulsar
