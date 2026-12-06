#include <Network/Settings/SelectionRestrictions.hpp>
#include <MarioKartWii/GlobalFunctions.hpp>
#include <MarioKartWii/UI/Page/Menu/KartSelect.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <Network/Comp/CompMode.hpp>

namespace Pulsar {
namespace UI {

// Competitive mode allows one kart and one bike per weight class
static bool IsCompVehicle(KartId kart) {
    switch (kart) {
        case BULLET_BIKE:
        case MINI_BEAST:
        case MACH_BIKE:
        case WILD_WING:
        case BOWSER_BIKE:
        case FLAME_FLYER:
            return true;
        default:
            return false;
    }
}

static void ApplyVehicleRestrictions(Pages::KartSelect *page) {
    page->Menu::OnActivate();
    if (Comp::IsCompModeActive()) {
        for (u32 i = 0; i < 36; ++i) page->isUnlocked[i] = page->isUnlocked[i] && IsCompVehicle(Pages::KartSelect::kartUIOrderToIDArray[i]);
        return;
    }
    if (Restrictions::IsVehicleRestrictionConfigActive() || !Restrictions::IsVehicleRestrictionEnabled())
        return;

    for (u32 i = 0; i < 36; ++i) {
        const KartId kart = Pages::KartSelect::kartUIOrderToIDArray[i];
        page->isUnlocked[i] = Restrictions::IsVehicleEnabled(kart);
    }
}
kmCall(0x80845524, ApplyVehicleRestrictions);

static void SetVehicleAnimationTypeAndDefault(VehicleModelControl *model, PageId pageId) {
    model->SetAnimationType(pageId);
    const bool isComp = Comp::IsCompModeActive();
    if (!isComp && !Restrictions::IsVehicleRestrictionEnabled())
        return;

    Pages::KartSelect *page = SectionMgr::sInstance->curSection->Get<Pages::KartSelect>();
    if (page == nullptr || model != &page->vehicleModel)
        return;

    const u32 weight = GetCharacterWeightClass(SectionMgr::sInstance->sectionParams->characters[0]);
    if (isComp) {
        // Keep the last used vehicle when it is allowed, otherwise default to the bike of the weight class
        KartId kart = SectionMgr::sInstance->sectionParams->combos[0].selKart;
        if (!IsCompVehicle(kart) || GetKartWeightClass(kart) != static_cast<s32>(weight))
            kart = weight == 0 ? BULLET_BIKE : weight == 1 ? MACH_BIKE : BOWSER_BIKE;
        // OnActivate already selected its own default through SelectButton, which stays highlighted unless it is deselected
        PushButton *previous = page->curSelect;
        ButtonMachine *button = page->GetButtonMachineById(static_cast<u8>(kart));
        if (previous != nullptr && previous != button && previous->IsSelected())
            previous->HandleDeselect(0, -1);
        page->SelectButton(*button);
        return;
    }
    for (u32 position = 0; position < Restrictions::VEHICLES_PER_WEIGHT; ++position) {
        const KartId kart = kartsSortedByWeight[weight][position];
        if (!Restrictions::IsVehicleEnabled(kart))
            continue;

        ButtonMachine *button = page->GetButtonMachineById(static_cast<u8>(kart));
        if (button == nullptr || button->manipulator.inaccessible)
            continue;
        page->SelectButton(*button);
        break;
    }
}

kmCall(0x80847658, SetVehicleAnimationTypeAndDefault);
kmCall(0x80847678, SetVehicleAnimationTypeAndDefault);

}  // namespace UI
}  // namespace Pulsar