#ifndef _PUL_WFC_
#define _PUL_WFC_
#include <kamek.hpp>
#include <MarioKartWii/UI/Page/Other/WFCMenu.hpp>
#include <Settings/UI/SettingsPanel.hpp>

// Extends WFCMainMenu to add a settings button
namespace Pulsar {
namespace UI {

class ExpWFCMain : public Pages::WFCMainMenu {
public:
    ExpWFCMain() {
        this->onSettingsClick.subject = this;
        this->onSettingsClick.ptmf = &ExpWFCMain::OnSettingsButtonClick;
        this->onMainClick.subject = this;
        this->onMainClick.ptmf = &ExpWFCMain::OnMainButtonClick;
        this->onOtherClick.subject = this;
        this->onOtherClick.ptmf = &ExpWFCMain::OnOtherButtonClick;
        this->onBattleClick.subject = this;
        this->onBattleClick.ptmf = &ExpWFCMain::OnBattleButtonClick;
        this->onLeaderboardClick.subject = this;
        this->onLeaderboardClick.ptmf = &ExpWFCMain::OnLeaderboardButtonClick;
        this->onBackButtonClick.ptmf = &ExpWFCMain::ExtOnBackButtonClick;
        this->onBackPress.ptmf = &ExpWFCMain::ExtOnBackPress;
        this->onButtonSelectHandler.ptmf = &ExpWFCMain::ExtOnButtonSelect;

        this->onStartPress.subject = this;
        this->onStartPress.ptmf = &ExpWFCMain::ExtOnStartPress;
    }
    void OnInit() override;
    void OnActivate() override;
    void BeforeControlUpdate() override;
    static void UpdatePlayerCountAndRank(LayoutUIControl &playerCount, LayoutUIControl &rankInfo);
    static void ShowRankDetails(Page &page);

private:
    void OnSettingsButtonClick(PushButton &pushButton, u32 r5);
    void ExtOnBackButtonClick(CtrlMenuBackButton &backButton, u32 hudSlotId);
    void ExtOnBackPress(u32 hudSlotId);
    void ExtOnButtonSelect(PushButton &pushButton, u32 hudSlotId);
    void OnMainButtonClick(PushButton &pushButton, u32 hudSlotId);
    void OnOtherButtonClick(PushButton &pushButton, u32 hudSlotId);
    void OnBattleButtonClick(PushButton &pushButton, u32 hudSlotId);
    void OnLeaderboardButtonClick(PushButton &pushButton, u32 hudSlotId);
    void ExtOnStartPress(u32 hudSlotId);

    PtmfHolder_2A<ExpWFCMain, void, PushButton &, u32> onSettingsClick;
    PtmfHolder_2A<ExpWFCMain, void, PushButton &, u32> onMainClick;
    PtmfHolder_2A<ExpWFCMain, void, PushButton &, u32> onOtherClick;
    PtmfHolder_2A<ExpWFCMain, void, PushButton &, u32> onBattleClick;
    PtmfHolder_2A<ExpWFCMain, void, PushButton &, u32> onLeaderboardClick;
    PtmfHolder_1A<ExpWFCMain, void, u32> onStartPress;
    PushButton settingsButton;
    PushButton mainButton;
    PushButton otherButton;
    PushButton battleButton;
    PushButton leaderboardButton;
    LayoutUIControl playerCount;
    LayoutUIControl rankInfo;

public:
    PulPageId topSettingsPage;
    static u32 lastClickedMainMenuButton;
    static const u32 compButtonId = 9;
};

class ExpWFCModeSel : public Pages::WFCModeSelect {
public:
    ExpWFCModeSel() : region(0xA) {
        this->onButtonSelectHandler.ptmf = &ExpWFCModeSel::OnModeButtonSelect;
        this->onModeButtonClickHandler.ptmf = &ExpWFCModeSel::OnModeButtonClick;
    }
    PageId GetNextPage() const override;
    void OnInit() override;
    void BeforeControlUpdate() override;
    static void InitButton(ExpWFCModeSel &self);
    static void OnActivatePatch();
    static void ClearModeContexts();

public:
    void OnModeButtonSelect(PushButton &modeButton, u32 hudSlotId);  // 8064c718
    void OnModeButtonClick(PushButton &pushButton, u32 r5);
    void ShowCompRating(u32 buttonId);

    PushButton ctButton;
    PushButton regButton;
    PushButton twoHundredButton;
    PushButton ottButton;
    PushButton itemRainButton;
    PushButton RRbattleButton;
    PushButton RRbattleButtonElim;
    LayoutUIControl vrButton;
    static u32 lastClickedButton;
    u32 region;
    static const u32 ctButtonId = 4;
    static const u32 regButtonId = 5;
    static const u32 twoHundredButtonId = 7;
    static const u32 ottButtonId = 6;
    static const u32 itemRainButtonId = 9;
    static const u32 RRbattleButtonId = 10;
    static const u32 RRbattleButtonIdElim = 11;
};
}  // namespace UI
}  // namespace Pulsar

#endif
