#include <kamek.hpp>
#include <include/c_wchar.h>
#include <MarioKartWii/UI/Ctrl/Menu/CtrlMenuText.hpp>
#include <MarioKartWii/UI/Page/Other/SELECTStageMgr.hpp>
#include <MarioKartWii/UI/Section/Section.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <UI/UI.hpp>
#include <Network/Rating/PlayerRating.hpp>
#include <Network/Worldwide.hpp>
#include <Network/Comp/CompLobby.hpp>
#include <GlobalFunction.hpp>

namespace Pulsar {
namespace UI {

static bool IsRoomAverageBmg(u32 bmgId) {
    switch (bmgId) {
        case 0x10e0:
        case 0x10e1:
        case 0x10e2:
        case 0x10e5:
        case 0x10e6:
        case 0x10e7:
        case 0x10e8:
        case 0x10e9:
        case 0x10ea:
            return true;
        default:
            return false;
    }
}

static u32 GetRoomAverage(const Pages::SELECTStageMgr &stageMgr, bool useBR) {
    u32 totalRating = 0;
    u32 playerCount = 0;
    const u32 count = stageMgr.playerCount < 12 ? stageMgr.playerCount : 12;

    for (u32 i = 0; i < count; ++i) {
        const PlayerInfo &player = stageMgr.infos[i];
        u32 vr = useBR ? player.br : player.vr;
        if (vr == 0xffff)
            vr = 0;
        if (player.hudSlotid == 0)
            vr = Network::GetPlayerRating(player.aid, useBR, vr);
        if (vr == 0)
            continue;

        totalRating += vr;
        ++playerCount;
    }

    return playerCount == 0 ? 0 : (totalRating + playerCount / 2) / playerCount;
}

static u32 GetVRControlValue(const u8 *stageAtPlayerOffset) {
    const PlayerInfo &player = *reinterpret_cast<const PlayerInfo *>(stageAtPlayerOffset + offsetof(Pages::SELECTStageMgr, infos));
    const bool useBR = WW::UsesBR(false);
    const u32 points = useBR ? player.br : player.vr;
    const u32 fallback = points == 0xffff ? 0xffffffff : points;
    return player.hudSlotid == 0 ? Network::GetPlayerRating(player.aid, useBR, fallback) : fallback;
}
kmCall(0x8064ac58, GetVRControlValue);

static u32 GetBRControlValue(const u8 *stageAtPlayerOffset) {
    const PlayerInfo &player = *reinterpret_cast<const PlayerInfo *>(stageAtPlayerOffset + offsetof(Pages::SELECTStageMgr, infos));
    const bool useBR = WW::UsesBR(true);
    const u32 points = useBR ? player.br : player.vr;
    const u32 fallback = points == 0xffff ? 0xffffffff : points;
    return player.hudSlotid == 0 ? Network::GetPlayerRating(player.aid, useBR, fallback) : fallback;
}
kmCall(0x8064ac8c, GetBRControlValue);

// Compare the expanded rating against the missing-player sentinel.
kmWrite32(0x8064ac64, 0x2c00ffff);
kmWrite32(0x8064ac98, 0x2c00ffff);

static void ShowRatingLabel(LayoutUIControl &control, const char *pane, u32 bmg, const Text::Info *info) {
    if (bmg && IsRegionalRoom())
        bmg = Comp::IsActive() ? WW::crLabel : WW::UsesBR(false) ? WW::brLabel : WW::vrLabel;
    control.SetTextBoxMessage(pane, bmg, info);
}
kmCall(0x8064ad04, ShowRatingLabel);
kmCall(0x8064ad18, ShowRatingLabel);

static void SetRoomAverageMessage(CtrlMenuInstructionText *instructionText, u32 bmgId, const Text::Info *text) {
    if (!IsRoomAverageBmg(bmgId) || instructionText == nullptr) {
        if (instructionText != nullptr)
            instructionText->SetMessage(bmgId, text);
        return;
    }

    Pages::SELECTStageMgr *stageMgr = nullptr;
    if (SectionMgr::sInstance != nullptr && SectionMgr::sInstance->curSection != nullptr) {
        stageMgr = SectionMgr::sInstance->curSection->Get<Pages::SELECTStageMgr>();
    }

    if (stageMgr == nullptr) {
        instructionText->SetMessage(bmgId, text);
        return;
    }

    static wchar_t message[48];
    const bool useBR = WW::UsesBR(IsPublicBattleRoom());
    swprintf(message, sizeof(message) / sizeof(message[0]), useBR ? L"Average BR: %ubr" : L"Average VR: %uvr", GetRoomAverage(*stageMgr, useBR));

    Text::Info info;
    info.strings[0] = message;
    instructionText->SetMessage(BMG_TEXT, &info);
}

// SELECTStageMgr::GetInstructionBmgId feeds these four instruction-text calls.
kmCall(0x8064aaac, SetRoomAverageMessage);  // VR page
kmCall(0x80839300, SetRoomAverageMessage);  // VS rule select
kmCall(0x808393a8, SetRoomAverageMessage);  // VS rule select (return path)
kmCall(0x8083ce64, SetRoomAverageMessage);  // Battle rule select

}  // namespace UI
}  // namespace Pulsar
