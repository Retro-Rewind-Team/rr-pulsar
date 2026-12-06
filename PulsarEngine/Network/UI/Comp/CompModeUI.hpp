#ifndef _PUL_COMP_MODE_UI_
#define _PUL_COMP_MODE_UI_
#include <kamek.hpp>
#include <Settings/UI/SettingsPageSelect.hpp>
#include <MarioKartWii/UI/Ctrl/CountDown.hpp>

namespace Pulsar {
namespace UI {

// Settings page select reused for the format vote shown before the first race of a competitive GP
class CompFormatVote : public SettingsPageSelect {
public:
    static const PulPageId id = PULPAGE_COMP_FORMAT_VOTE;
    CompFormatVote();
    void OnActivate() override;
    void BeforeControlUpdate() override;

private:
    void OnFormatClick(PushButton &button, u32 hudSlotId);
    void OnFormatSelect(PushButton &button, u32 hudSlotId);
    void OnFormatBackPress(u32 hudSlotId) {
    }
    void ShowWaiting();
    void SetPreparingRaceVisible(bool visible);

    CountDown countdown;
    CountDown *previousCountdown;
    bool isWaiting;
    bool isClosing;
};

}  // namespace UI
}  // namespace Pulsar

#endif
