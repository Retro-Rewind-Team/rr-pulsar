#ifndef _PULSAR_UI_TTPRACTICE_
#define _PULSAR_UI_TTPRACTICE_

#include <kamek.hpp>
#include <MarioKartWii/UI/Ctrl/Menu/CtrlMenuText.hpp>
#include <MarioKartWii/UI/Ctrl/PushButton.hpp>
#include <MarioKartWii/UI/Page/Menu/Menu.hpp>
#include <UI/UI.hpp>

namespace Pulsar {
namespace TTPractice {

// Two-button menu shared by the practice select and confirm pages
class ChoicePage : public ::Pages::MenuInteractable {
public:
    ChoicePage(PageId prevPageId, const u32 *buttonBmgs, const u32 *bottomBmgs);
    ~ChoicePage() override;

    void OnInit() override;
    void OnActivate() override;
    void BeforeEntranceAnimations() override;
    int GetActivePlayerBitfield() const override {
        return this->activePlayerBitfield;
    }
    int GetPlayerBitfield() const override {
        return this->playerBitfield;
    }
    ManipulatorManager &GetManipulatorManager() override {
        return this->controlsManipulatorManager;
    }
    UIControl *CreateExternalControl(u32 controlId) override;
    UIControl *CreateControl(u32 controlId) override;

    virtual void OnButtonClick(PushButton &button, u32 hudSlotId) = 0;
    virtual void OnBackPress(u32 hudSlotId);

private:
    void OnButtonSelect(PushButton &button, u32 hudSlotId);

    const u32 *buttonBmgs;
    const u32 *bottomBmgs;
    CtrlMenuPageTitleText title;
    CtrlMenuInstructionText bottom;
    PushButton buttons[2];
    PtmfHolder_2A<ChoicePage, void, PushButton &, u32> onButtonClickHandler;
    PtmfHolder_2A<ChoicePage, void, PushButton &, u32> onButtonSelectHandler;
    PtmfHolder_1A<ChoicePage, void, u32> onBackPressHandler;
};

class SelectPage : public ChoicePage {
public:
    static const UI::PulPageId id = UI::PULPAGE_TTPRACTICESELECT;
    SelectPage();
    void OnButtonClick(PushButton &button, u32 hudSlotId) override;
    void OnBackPress(u32 hudSlotId) override;
};

class ConfirmPage : public ChoicePage {
public:
    static const UI::PulPageId id = UI::PULPAGE_TTPRACTICECONFIRM;
    ConfirmPage();
    void OnButtonClick(PushButton &button, u32 hudSlotId) override;
};

}  // namespace TTPractice
}  // namespace Pulsar

#endif
