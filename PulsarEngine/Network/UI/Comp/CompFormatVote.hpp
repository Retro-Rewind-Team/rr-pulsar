#ifndef _PULSAR_COMP_FORMAT_VOTE_
#define _PULSAR_COMP_FORMAT_VOTE_
#include <kamek.hpp>
#include <Settings/UI/SettingsPageSelect.hpp>
#include <MarioKartWii/UI/Ctrl/CountDown.hpp>

namespace Pulsar {
namespace UI {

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
    void CastVote(u8 vote);
    void SetPreparingRaceVisible(bool visible);

    CountDown countdown;
    CountDown *previousCountdown;
    bool isWaiting;
    bool isClosing;
};

}  // namespace UI
}  // namespace Pulsar

#endif
