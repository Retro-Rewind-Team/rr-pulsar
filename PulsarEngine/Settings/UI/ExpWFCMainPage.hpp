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
        onGroupClick.subject = this;
        onGroupClick.ptmf = &ExpWFCMain::ChooseGroup;
        left.subject = right.subject = this;
        left.ptmf = &ExpWFCMain::PreviousGroups;
        right.ptmf = &ExpWFCMain::NextGroups;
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
    void ChooseGroup(PushButton &button, u32 hudSlot);
    void PreviousGroups(u32 hudSlot);
    void NextGroups(u32 hudSlot);
    void ShowGroups(u32 page);
    void OnLeaderboardButtonClick(PushButton &pushButton, u32 hudSlotId);
    void ExtOnStartPress(u32 hudSlotId);

    PtmfHolder_2A<ExpWFCMain, void, PushButton &, u32> onSettingsClick;
    PtmfHolder_2A<ExpWFCMain, void, PushButton &, u32> onGroupClick;
    PtmfHolder_1A<ExpWFCMain, void, u32> left, right;
    u32 groupPage;
    PtmfHolder_2A<ExpWFCMain, void, PushButton &, u32> onLeaderboardClick;
    PtmfHolder_1A<ExpWFCMain, void, u32> onStartPress;
    PushButton settingsButton;
    PushButton groupButtons[3];
    PushButton leaderboardButton;
    LayoutUIControl playerCount;
    LayoutUIControl rankInfo;
    bool checkMultiplierOnEntry;

public:
    PulPageId topSettingsPage;
    static u32 selectedGroup;
};

class ExpWFCModeSel : public Pages::WFCModeSelect {
public:
    ExpWFCModeSel() : buttons(nullptr), modePage(0), selectedMode(0), active(false) {
        left.subject = right.subject = this;
        left.ptmf = &ExpWFCModeSel::PreviousModes;
        right.ptmf = &ExpWFCModeSel::NextModes;
        this->onButtonSelectHandler.ptmf = &ExpWFCModeSel::OnModeButtonSelect;
        this->onModeButtonClickHandler.ptmf = &ExpWFCModeSel::OnModeButtonClick;
    }
    void OnInit() override;
    void BeforeControlUpdate() override;
    PageId GetNextPage() const override;
    static void InitButton(ExpWFCModeSel &self);
    static void ActivateModes();
    ~ExpWFCModeSel() override {
        delete[] buttons;
    }
    static void ClearModeContexts();
    void OnModeButtonSelect(PushButton &modeButton, u32 hudSlotId);
    void OnModeButtonClick(PushButton &pushButton, u32 r5);

private:
    void PreviousModes(u32 hudSlot);
    void NextModes(u32 hudSlot);
    void ShowModes(u32 page, u32 slot = 0);
    PushButton &Button(u32 slot);
    PtmfHolder_1A<ExpWFCModeSel, void, u32> left, right;
    PushButton *buttons;
    LayoutUIControl vrButton;
    u32 modePage, selectedMode;
    bool active;
};
}  // namespace UI
}  // namespace Pulsar

#endif
