#include <kamek.hpp>
#include <include/c_string.h>
#include <Gamemodes/PracticeMode/TTPracticeInternal.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/Objects/Collidable/Itembox/Itembox.hpp>
#include <MarioKartWii/Objects/ObjectsMgr.hpp>
#include <MarioKartWii/Input/ControllerHolder.hpp>
#include <MarioKartWii/Audio/RSARPlayer.hpp>
#include <PulsarSystem.hpp>

namespace Pulsar {
namespace TTPractice {

static void UpdateItembox(Objects::Itembox &itembox) {
    if (IsEnabled() && !AreItemBoxesEnabled()) {
        itembox.isActive = 0;
        itembox.timer = 0;
        itembox.respawnTime = 0x7fffffff;
        itembox.DisableCollision();
        itembox.ToggleVisible(false);
        return;
    }
    itembox.Itembox::Update();
}
kmWritePointer(0x808d7bd4, UpdateItembox);

static int CompareHiddenItembox(const char *objectName, const char *hiddenName) {
    if (IsEnabled() && AreItemBoxesEnabled())
        return 1;
    return strcmp(objectName, hiddenName);
}
kmCall(0x808275a4, CompareHiddenItembox);
kmCall(0x808275cc, CompareHiddenItembox);
kmCall(0x808275f4, CompareHiddenItembox);
kmCall(0x80827644, CompareHiddenItembox);
kmCall(0x8082766c, CompareHiddenItembox);

extern "C" Raceinfo *sInstance__8Raceinfo;
extern "C" bool areObjectsFrozen = false;
static bool isFreezeToggledOff = false;

static void ResetObjectFreezeToggle() {
    isFreezeToggledOff = false;
}
static SectionLoadHook ResetObjectFreezeToggleOnSectionLoad(ResetObjectFreezeToggle);

// Wii Wheel/Nunchuck: hold minus. Classic/GCN: hold D-pad down
void UpdateObjectFreezeToggle(Item::Player &player) {
    Input::ControllerHolder &holder = player.GetControllerHolder();
    if (holder.curController == nullptr)
        return;

    u16 toggleInput = PAD::PAD_BUTTON_DOWN;
    switch (holder.curController->GetType()) {
        case WHEEL:
        case NUNCHUCK:
            toggleInput = WPAD::WPAD_BUTTON_MINUS;
            break;
        case CLASSIC:
            toggleInput = WPAD::WPAD_CL_BUTTON_DOWN;
            break;
    }
    const bool isHeld = (holder.inputStates[0].buttonRaw & toggleInput) != 0;
    if (UpdateHoldTimer(playerStates[player.hudSlotId].freezeTimer, isHeld)) {
        isFreezeToggledOff = !isFreezeToggledOff;
        Audio::RSARPlayer::sInstance->PlaySound(SOUND_ID_NEW_RECORD, 0);
    }
}

// Objects still run their first updates so models, visibility and collision are set up, then stay in that frame 0 state
static void FreezeObjects(ObjectsMgr &objectsMgr) {
    areObjectsFrozen = IsEnabled() && IsObjectFreezeEnabled() && !isFreezeToggledOff && Raceinfo::sInstance->introTimer > 10;
    objectsMgr.Update();
}
kmCall(0x80554bb8, FreezeObjects);

// Item boxes (0x65) keep updating so they can still respawn
bool IsObjectFrozen(const Object &object) {
    return areObjectsFrozen && object.objId != 0x65;
}

// KCL objects compute their collision state from raceFrames - timeOffset, so a timeOffset of raceFrames keeps them at frame 0
asm static void FreezeObjectCollisionR27() {
    ASM(
        nofralloc;
        mr r27, r9;
        lis r12, areObjectsFrozen@ha;
        lbz r12, areObjectsFrozen@l(r12);
        cmpwi r12, 0;
        beqlr;
        lis r12, sInstance__8Raceinfo@ha;
        lwz r12, sInstance__8Raceinfo@l(r12);
        lwz r27, 0x20(r12);
        blr;)
}
kmCall(0x8081be74, FreezeObjectCollisionR27);
kmCall(0x8081bfcc, FreezeObjectCollisionR27);
kmCall(0x8081c7f8, FreezeObjectCollisionR27);
kmCall(0x8081c988, FreezeObjectCollisionR27);

asm static void FreezeObjectCollisionR28() {
    ASM(
        nofralloc;
        mr r28, r9;
        lis r12, areObjectsFrozen@ha;
        lbz r12, areObjectsFrozen@l(r12);
        cmpwi r12, 0;
        beqlr;
        lis r12, sInstance__8Raceinfo@ha;
        lwz r12, sInstance__8Raceinfo@l(r12);
        lwz r28, 0x20(r12);
        blr;)
}
kmCall(0x8081bcc4, FreezeObjectCollisionR28);
kmCall(0x8081bd9c, FreezeObjectCollisionR28);
kmCall(0x8081c5d0, FreezeObjectCollisionR28);
kmCall(0x8081c6e4, FreezeObjectCollisionR28);

}  // namespace TTPractice
}  // namespace Pulsar
