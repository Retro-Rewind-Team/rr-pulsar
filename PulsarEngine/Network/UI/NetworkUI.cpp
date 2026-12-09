#include <kamek.hpp>
#include <MarioKartWii/RKNet/RH1.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/UI/Page/Other/GlobeSearch.hpp>
#include <Network/Comp/CompMode.hpp>
#include <PulsarSystem.hpp>
#include <UI/UI.hpp>

kmWrite32(0x80609268, 0x7f63db78);
namespace Pulsar {
namespace UI {

void PatchGlobeSearchBMG(Pages::GlobeSearch *globeSearch) {
    globeSearch->countdown.Update();
    if (System::sInstance->netMgr.deniesCount >= 3)
        globeSearch->messageWindow.LayoutUIControl::SetMessage(UI::BMG_TOO_MANY_DENIES);
}
kmCall(0x8060926c, PatchGlobeSearchBMG);

static bool CanEnterGlobeLiveView(RKNet::RH1Handler *rh1) {
    return (!Comp::IsCompModeActive() || Comp::rejoinGroupId != 0) && rh1 != nullptr && rh1->HasValidCourse() && rh1->GetAidsBelongingToPlayer() != nullptr;
}
kmCall(0x80609d8c, CanEnterGlobeLiveView);

static void UpdateGlobeSearch(Pages::GlobeSearch *page) {
    if (page->phase == Pages::GlobeSearch::PHASE_OPPONENTS_REVEALED && static_cast<s32>(page->curStateDuration - page->opponentsRevealedFrame) > 120) {
        const RKNet::Controller *controller = RKNet::Controller::sInstance;
        const RKNet::ControllerSub &sub = controller->subs[controller->currentSub];
        if (sub.connectionCount > 1 && !sub.matchingSuspended && !CanEnterGlobeLiveView(RKNet::RH1Handler::sInstance))
            return;
    }
    page->Pages::GlobeSearch::AfterControlUpdate();
}
kmWritePointer(0x808bab1c, UpdateGlobeSearch);

}  // namespace UI
}  // namespace Pulsar