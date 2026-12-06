#ifndef _PUL_ONLINE_MODE_SELECT_
#define _PUL_ONLINE_MODE_SELECT_
#include <kamek.hpp>
#include <MarioKartWii/UI/Page/Other/WFCMenu.hpp>
#include <MarioKartWii/UI/Page/Other/Message.hpp>
#include <UI/UI.hpp>

// Page shown before the WFC main menu to choose between the public and competitive worldwides
namespace Pulsar {
namespace UI {

class OnlineModeSelect : public Pages::WFCMainMenu {
public:
    static const PulPageId id = PULPAGE_ONLINE_MODE_SELECT;
    OnlineModeSelect() {
        this->onSettingsClick.subject = this;
        this->onSettingsClick.ptmf = &OnlineModeSelect::OnSettingsButtonClick;
        this->onWorldwideClick.subject = this;
        this->onWorldwideClick.ptmf = &OnlineModeSelect::OnWorldwideButtonClick;
        this->onCompClick.subject = this;
        this->onCompClick.ptmf = &OnlineModeSelect::OnCompButtonClick;
        this->onButtonSelectHandler.ptmf = &OnlineModeSelect::ExtOnButtonSelect;
        this->onStartPress.subject = this;
        this->onStartPress.ptmf = &OnlineModeSelect::OnStartPress;
    }
    void OnInit() override;
    void OnActivate() override;
    void BeforeControlUpdate() override;
    static bool IsAvailable();

    PushButton publicButton;
    PushButton compButton;

private:
    void OnSettingsButtonClick(PushButton &pushButton, u32 hudSlotId);
    void OnWorldwideButtonClick(PushButton &pushButton, u32 hudSlotId);
    void OnCompButtonClick(PushButton &pushButton, u32 hudSlotId);
    void ExtOnButtonSelect(PushButton &pushButton, u32 hudSlotId);
    void OnStartPress(u32 hudSlotId);

    PtmfHolder_2A<OnlineModeSelect, void, PushButton &, u32> onSettingsClick;
    PtmfHolder_2A<OnlineModeSelect, void, PushButton &, u32> onWorldwideClick;
    PtmfHolder_2A<OnlineModeSelect, void, PushButton &, u32> onCompClick;
    PushButton settingsButton;
    PtmfHolder_1A<OnlineModeSelect, void, u32> onStartPress;
    LayoutUIControl playerCount;
    LayoutUIControl rankInfo;
};

}  // namespace UI
}  // namespace Pulsar

#endif
