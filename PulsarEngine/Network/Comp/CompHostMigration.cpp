#include <Network/Comp/CompLobby.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <MarioKartWii/UI/Page/Other/SELECTStageMgr.hpp>
#include <MarioKartWii/UI/Page/Other/WWRaceSupporting.hpp>
#include <MarioKartWii/RKNet/SELECT.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/Race/RaceData.hpp>

namespace Pulsar {
namespace Comp {

// Voting uses public room checks so a host change keeps the GP alive.
static SectionId VotingSection() {
    const SectionId id = SectionMgr::sInstance->curSection->sectionId;
    return id == SECTION_P1_WIFI_FROOM_VS_VOTING && IsActive() ? SECTION_P1_WIFI_VS_VOTING : id;
}
kmCall(0x8065034c, VotingSection);
kmCall(0x8064389c, VotingSection);

// Restore the section ID and the initial disconnect flag for each caller.
kmWriteNop(0x80650350);
kmWriteNop(0x80650354);
kmWrite32(0x80650358, 0x38e00000);
kmWrite32(0x8065035c, 0x7c601b78);
kmWriteNop(0x806438a0);
kmWriteNop(0x806438a4);
kmWrite32(0x806438a8, 0x38000000);
kmWrite32(0x806438ac, 0x7c661b78);

static void UpdateRaceEnd(Pages::WWRaceEndWait *page) {
    SectionMgr *sectionMgr = SectionMgr::sInstance;
    if (page->state != 0 || sectionMgr->curSection->sectionId != SECTION_P1_WIFI_FRIEND_VS || !IsActive()) {
        page->Pages::WWRaceEndWait::AfterControlUpdate();
        return;
    }

    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const RKNet::ControllerSub &sub = controller->subs[controller->currentSub];
    if (sub.connectionCount <= 1 || sub.matchingSuspended) {
        sectionMgr->SetNextSection(SECTION_P1_WIFI_VS_VOTING, 0);
        page->state = 1;
    }
}
kmWritePointer(0x808c024c, UpdateRaceEnd);

static RKNet::SELECTHandler *CreateSELECT(RKNet::OnlineMode mode) {
    if (SectionMgr::sInstance->curSection->sectionId == SECTION_P1_WIFI_FROOM_VS_VOTING && IsActive())
        mode = RKNet::ONLINEMODE_PUBLIC_VS;
    return RKNet::SELECTHandler::CreateInstance(mode);
}
kmCall(0x8064fd68, CreateSELECT);

static void UpdateOnlineParams(Pages::SELECTStageMgr *page) {
    page->UpdateOnlineParams();
    if (IsLobbyActive())
        Racedata::sInstance->menusScenario.settings.gamemode = MODE_PUBLIC_VS;
}
kmCall(0x80643cf0, UpdateOnlineParams);

}  // namespace Comp
}  // namespace Pulsar
