#include <kamek.hpp>
#include <Gamemodes/PracticeMode/TTPracticeInternal.hpp>
#include <MarioKartWii/Input/ControllerHolder.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <PulsarSystem.hpp>
#include <Settings/Settings.hpp>

namespace Pulsar {
namespace TTPractice {

const ItemId ITEM_WHEEL_ITEMS[ITEM_COUNT] = {TRIPLE_MUSHROOM, GOLDEN_MUSHROOM, MEGA_MUSHROOM, STAR, BULLET_BILL, THUNDER_CLOUD, MUSHROOM};
PlayerState playerStates[4];
static bool isPracticeMode = false;

static void ClearSavedRespawns() {
    for (u32 i = 0; i < 4; ++i) {
        PlayerState &state = playerStates[i];
        state.hasSavedRespawn = false;
        state.saveTimer = 0;
        state.loadTimer = 0;
        state.freezeTimer = 0;
        state.itemTimer = 0;
    }
}
static SectionLoadHook ClearSavedRespawnsOnSectionLoad(ClearSavedRespawns);

void SetPracticeMode(bool enabled) {
    isPracticeMode = enabled;
    ClearSavedRespawns();
    for (u32 i = 0; i < 4; ++i) {
        PlayerState &state = playerStates[i];
        state.itemIdx = 0;
        state.stickDirection = 0;
        state.hasGrantedItem = false;
        state.canRefillOnUse = false;
    }
}

bool IsPracticeSelected() {
    return isPracticeMode;
}

static bool IsTTSection() {
    const SectionMgr *sectionMgr = SectionMgr::sInstance;
    if (sectionMgr == nullptr)
        return false;
    const Section *section = sectionMgr->curSection;
    const SectionId id = section != nullptr ? section->sectionId : sectionMgr->nextSectionId;
    return id == SECTION_TT;
}

bool IsEnabled() {
    const Racedata *racedata = Racedata::sInstance;
    return isPracticeMode && IsTTSection() && racedata != nullptr && racedata->racesScenario.settings.gamemode == MODE_TIME_TRIAL;
}

bool IsPracticePlayer(const Item::Player &player) {
    return IsEnabled() && player.isHuman && !player.isRemote && player.hudSlotId < 4;
}

bool AreItemBoxesEnabled() {
    return !Settings::Mgr::IsCreated() || Settings::Mgr::Get().GetSettingValue(Settings::SETTING_TTPRACTICE_ITEMBOXES) == TTPRACTICE_ITEMBOXES_ENABLED;
}

bool IsObjectFreezeEnabled() {
    return !Settings::Mgr::IsCreated() || Settings::Mgr::Get().GetSettingValue(Settings::SETTING_TTPRACTICE_OBJECTFREEZE) == TTPRACTICE_OBJECTFREEZE_ENABLED;
}

ItemId GetStartingItem(u32 hudSlotId) {
    if (hudSlotId >= 4)
        hudSlotId = 0;
    return ITEM_WHEEL_ITEMS[playerStates[hudSlotId].itemIdx];
}

// Classic and GCN controllers use the right/C stick for practice inputs
bool GetRightStick(Item::Player &player, float &x, float &y) {
    Input::Controller *controller = player.GetControllerHolder().curController;
    if (controller == nullptr)
        return false;

    switch (controller->GetType()) {
        case CLASSIC: {
            const Vec2D &stick = static_cast<Input::WiiController *>(controller)->kpadStatus[0].extStatus.cl.stickR;
            x = stick.x;
            y = stick.z;
            return true;
        }
        case GCN: {
            const Input::GCNController *gcn = static_cast<Input::GCNController *>(controller);
            x = gcn->cStickHorizontal;
            y = gcn->cStickVertical;
            return true;
        }
        default:
            return false;
    }
}

}  // namespace TTPractice
}  // namespace Pulsar
