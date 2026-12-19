#include <MarioKartWii/UI/Page/Other/GlobeSearch.hpp>
#include <MarioKartWii/UI/Page/Other/Message.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <MarioKartWii/UI/Text/Text.hpp>
#include <Settings/UI/ExpWFCMainPage.hpp>
#include <Settings/UI/SettingsPageSelect.hpp>
#include <UI/UI.hpp>
#include <Network/Ranking.hpp>
#include <UI/PlayerCount.hpp>
#include <PulsarSystem.hpp>
#include <Network/ServerDateTime.hpp>
#include <Network/PCP/PCP.hpp>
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

// Port mapping status in the WFC menu title
// Active:  "<title> - PCP" or "<title> - NAT-PMP" in green.
// Refused: "<title> - PCP E<code>" or "<title> - NAT-PMP E<code>" in red. The two protocols use
//          different codes (3, 4 and 5 mean different things), so the code is never shown alone.
// Every other state shows the plain title. The title is only redrawn when what it shows changes.

static const wchar_t PCP_COLOR_GREEN[] = {0x001A, 0x0800, 0x0001, 0x0033};  // BMG escape: text color
static const wchar_t PCP_COLOR_RED[] = {0x001A, 0x0800, 0x0001, 0x0017};
static const u32 PCP_COLOR_LEN = sizeof(PCP_COLOR_GREEN) / sizeof(PCP_COLOR_GREEN[0]);

// What the title shows, as one number: kind | protocol | result code.
enum PcpTitleKey {
    PCP_TITLE_PLAIN = 0,
    PCP_TITLE_NATPMP = 1 << 16,
    PCP_TITLE_ACTIVE = 1 << 24,
    PCP_TITLE_REJECTED = 2 << 24,  // | the router's result code in the low 16 bits
};

static u32 s_wfcTitleBmg = 0;
static s32 s_wfcTitleKey = -1;  // -1: nothing drawn yet
static wchar_t s_wfcTitleBuffer[128];

static s32 GetTitleKey(const Network::PCP::UiStatus &pcp) {
    s32 key;
    u32 natPmpFlag;  // same rule as GetUiProtocolName()
    if (pcp.state == Network::PCP::UI_ACTIVE) {
        key = PCP_TITLE_ACTIVE;
        natPmpFlag = Network::PCP::FLAG_NAT_PMP;
    } else if (pcp.state == Network::PCP::UI_REJECTED) {
        key = PCP_TITLE_REJECTED | (pcp.result & 0xFFFF);
        natPmpFlag = Network::PCP::FLAG_NAT_PMP_ERROR;
    } else {
        return PCP_TITLE_PLAIN;
    }
    if (pcp.flags & natPmpFlag)
        key |= PCP_TITLE_NATPMP;
    return key;
}

// Copies BMG text without cutting an escape sequence in half. An escape starts with 0x001A; the
// high byte of the next character is its length in bytes. Its content is copied by that length,
// like the game's own text code does: a parameter can be 0 (e.g. color 0), so a zero inside an
// escape is not the end of the string. Returns the number of characters copied.
static u32 CopyBmgText(wchar_t *dest, const wchar_t *src, u32 maxLen) {
    u32 out = 0;
    while (*src != L'\0') {
        u32 count = 1;
        if (*src == 0x001A)
            count = (static_cast<u16>(src[1]) >> 8) / sizeof(wchar_t);
        if (count == 0 || out + count >= maxLen)
            break;
        for (u32 i = 0; i < count; ++i) dest[out++] = src[i];
        src += count;
    }
    dest[out] = L'\0';
    return out;
}

// Appends an ASCII string. Returns the new length.
static u32 AppendAscii(wchar_t *buf, u32 len, u32 maxLen, const char *text) {
    while (*text != '\0' && len + 1 < maxLen) buf[len++] = static_cast<wchar_t>(*text++);
    buf[len] = L'\0';
    return len;
}

// base + color + " - PCP" / " - NAT-PMP" (+ " E<code>" if refused). If that does not fit, only base.
static void BuildPcpTitle(wchar_t *buf, u32 maxLen, const wchar_t *base, const Network::PCP::UiStatus &pcp) {
    static const u32 SUFFIX_ROOM = 24;  // " - NAT-PMP E-2147483648" + terminator
    u32 len = CopyBmgText(buf, base, maxLen);
    if (len + PCP_COLOR_LEN + SUFFIX_ROOM > maxLen)
        return;

    const bool rejected = pcp.state == Network::PCP::UI_REJECTED;
    const wchar_t *color = rejected ? PCP_COLOR_RED : PCP_COLOR_GREEN;
    for (u32 i = 0; i < PCP_COLOR_LEN; ++i) buf[len++] = color[i];
    len = AppendAscii(buf, len, maxLen, " - ");
    len = AppendAscii(buf, len, maxLen, Network::PCP::GetUiProtocolName(pcp));
    if (rejected)
        swprintf(buf + len, maxLen - len, L" E%d", static_cast<int>(pcp.result));
}

static const wchar_t *GetTitleText(const LayoutUIControl &title, u32 bmgId) {
    const BMGHolder *holders[2] = {&title.commonBmgs, &title.curFileBmgs};
    for (u32 i = 0; i < 2; ++i) {
        if (holders[i]->info == nullptr)
            continue;
        const s32 msgId = holders[i]->GetMsgId(bmgId);
        if (msgId < 0)
            continue;
        const wchar_t *msg = holders[i]->GetMsgByMsgId(msgId);
        if (msg != nullptr)
            return msg;
    }
    return GetCustomMsg(bmgId);
}

// Sets the title for the current status. force = false: only if what it shows changed.
// info is passed on for the plain title; it only exists during the game's own call.
static void UpdateWFCMainTitle(CtrlMenuPageTitleText &title, const Text::Info *info, bool force) {
    Network::PCP::UiStatus pcp;
    Network::PCP::GetUiStatus(pcp);
    const s32 key = GetTitleKey(pcp);
    if (!force && key == s_wfcTitleKey)
        return;
    s_wfcTitleKey = key;

    const wchar_t *base = key != PCP_TITLE_PLAIN ? GetTitleText(title, s_wfcTitleBmg) : static_cast<const wchar_t *>(nullptr);
    if (base == nullptr) {
        title.SetMessage(s_wfcTitleBmg, info);
        return;
    }
    BuildPcpTitle(s_wfcTitleBuffer, sizeof(s_wfcTitleBuffer) / sizeof(s_wfcTitleBuffer[0]), base, pcp);
    Text::Info pcpInfo;
    pcpInfo.strings[0] = s_wfcTitleBuffer;
    title.SetMessage(BMG_TEXT, &pcpInfo);
}

// Replaces the game's two calls that set the WFC menu title.
static void WFCMainTitle(CtrlMenuPageTitleText &title, u32 bmgId, Text::Info *info) {
    s_wfcTitleBmg = bmgId;
    UpdateWFCMainTitle(title, info, true);
}
kmCall(0x8064b9e8, WFCMainTitle);
kmCall(0x8064b9fc, WFCMainTitle);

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
    s_wfcTitleBmg = 0;
    s_wfcTitleKey = -1;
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

void ExpWFCMain::OnLeaderboardButtonClick(PushButton &pushButton, u32 hudSlotId) {
    this->nextPageId = static_cast<PageId>(PULPAGE_VRLEADERBOARD);
    this->EndStateAnimated(0, pushButton.GetAnimationFrameSize());
}

void ExpWFCMain::ExtOnStartPress(u32) {
    Pages::MessageBoxTransparent *messageBox = SectionMgr::sInstance->curSection->Get<Pages::MessageBoxTransparent>();
    if (messageBox == nullptr)
        return;

    s_rankDetailsBuffer[0] = L'\0';
    Ranking::FormatRankDetailsMessage(s_rankDetailsBuffer, sizeof(s_rankDetailsBuffer) / sizeof(s_rankDetailsBuffer[0]));

    Text::Info info;
    info.strings[0] = s_rankDetailsBuffer;
    messageBox->Reset();
    messageBox->SetMessageWindowText(UI::BMG_TEXT, &info);
    this->AddPageLayer(PAGE_MESSAGE_BOX_TRANSPARENT, 0);
}

void ExpWFCMain::ExtOnButtonSelect(PushButton &button, u32 hudSlotId) {
    if (button.buttonId != 5) {
        this->OnButtonSelect(button, hudSlotId);
    }
    this->bottomText.SetMessage(BMG_RANKING_TEXT, 0);
}

void ExpWFCMain::BeforeControlUpdate() {
    WFCMainMenu::BeforeControlUpdate();

    int totalPlayers;
    PlayerCount::GetNumbersTotal(totalPlayers);

    Text::Info info;
    info.intToPass[0] = totalPlayers;
    this->playerCount.SetTextBoxMessage("go", BMG_PLAYER_COUNT, &info);

    wchar_t rankBuf[48];
    rankBuf[0] = L'\0';
    Ranking::FormatRankMessage(rankBuf, sizeof(rankBuf) / sizeof(rankBuf[0]));
    Text::Info rankInfoTxt;
    rankInfoTxt.strings[0] = rankBuf;
    this->rankInfo.SetTextBoxMessage("go", UI::BMG_TEXT, &rankInfoTxt);
    this->rankInfo.SetPaneVisibility("capsul_null", true);

    if (s_wfcTitleBmg != 0)
        UpdateWFCMainTitle(this->ctrlMenuPageTitleText, nullptr, false);
}

// ExpWFCModeSel
kmWrite32(0x8064c284, 0x38800001);  // distance func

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

    if (id == ottButtonId) {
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

    page->vsButton.SetMessage(BMG_VS_BUTTON);

    if (!isHidden) {
        const bool isMainMode = ExpWFCMain::lastClickedMainMenuButton == 6;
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
    }
}
kmCall(0x8064c5f0, ExpWFCModeSel::OnActivatePatch);

void ExpWFCModeSel::OnModeButtonSelect(PushButton &modeButton, u32 hudSlotId) {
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
