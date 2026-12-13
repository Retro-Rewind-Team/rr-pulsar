#include <kamek.hpp>
#include <include/c_string.h>
#include <Gamemodes/PracticeMode/TTPracticeInternal.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/Objects/Collidable/Itembox/Itembox.hpp>
#include <MarioKartWii/Objects/ObjectsMgr.hpp>
#include <MarioKartWii/KCL/KCLController.hpp>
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

static bool areObjectsFrozen = false;
static bool isFreezeToggledOff = false;
extern "C" u32 frozenFrames = 0;

static void ResetObjectFreeze() {
    isFreezeToggledOff = false;
    frozenFrames = 0;
}
static SectionLoadHook ResetObjectFreezeOnSectionLoad(ResetObjectFreeze);

// Wii Wheel/Nunchuck: hold minus. Classic/GCN: hold D-pad down
void UpdateObjectFreezeToggle(Item::Player &player) {
    Input::ControllerHolder &holder = player.GetControllerHolder();
    if (holder.curController == nullptr)
        return;

    u16 toggleInput = PAD::PAD_BUTTON_DOWN;
    u16 respawnInputs = 0;
    switch (holder.curController->GetType()) {
        case WHEEL:
            toggleInput = WHEEL_PRACTICE_BUTTON;
            respawnInputs = WHEEL_LOAD_BUTTON | WHEEL_SAVE_BUTTON;
            break;
        case NUNCHUCK:
            toggleInput = WPAD::WPAD_BUTTON_MINUS;
            break;
        case CLASSIC:
            toggleInput = WPAD::WPAD_CL_BUTTON_DOWN;
            break;
    }
    const u16 buttons = holder.inputStates[0].buttonRaw;
    const bool isHeld = (buttons & toggleInput) != 0 && (buttons & respawnInputs) == 0;
    if (UpdateHoldTimer(playerStates[player.hudSlotId].freezeTimer, isHeld)) {
        isFreezeToggledOff = !isFreezeToggledOff;
        Audio::RSARPlayer::sInstance->PlaySound(SOUND_ID_NEW_RECORD, 0);
    }
}

static void FreezeObjects(ObjectsMgr &objectsMgr) {
    areObjectsFrozen = IsEnabled() && IsObjectFreezeEnabled() && !isFreezeToggledOff && Raceinfo::sInstance->introTimer > 10;
    if (areObjectsFrozen && Raceinfo::sInstance->raceFrames > 0)
        ++frozenFrames;
    objectsMgr.Update();
}
kmCall(0x80554bb8, FreezeObjects);

// Item boxes and their variants (f_itembox, w_itembox...) keep updating, they only place their model in Update
void UpdateObject(Object &object) {
    if (areObjectsFrozen && strstr(object.GetName(), "itembox") == nullptr)
        return;
    Raceinfo::sInstance->raceFrames -= frozenFrames;
    object.Update();
    Raceinfo::sInstance->raceFrames += frozenFrames;
}

// Frozen moving KCL objects keep their last road velocity, which would keep pushing karts on them
static void FreezeRoadVelocity(CollisionInfo &info, CollisionInfo &rhs, const Mtx34 &mtx, const Vec3 &roadVelocity) {
    const Vec3 zero(0.0f, 0.0f, 0.0f);
    info.TransformInfo(rhs, mtx, areObjectsFrozen ? zero : roadVelocity);
}
kmCall(0x807c5350, FreezeRoadVelocity);
kmCall(0x807c54c8, FreezeRoadVelocity);
kmCall(0x807c5a08, FreezeRoadVelocity);
kmCall(0x807c5b9c, FreezeRoadVelocity);
kmCall(0x807c60e8, FreezeRoadVelocity);
kmCall(0x807c6278, FreezeRoadVelocity);
kmCall(0x807c6800, FreezeRoadVelocity);
kmCall(0x807c69ac, FreezeRoadVelocity);

// KCL collision uses raceFrames - timeOffset, so adding frozenFrames puts it on the same clock as the object updates
static asmFunc FreezeObjectCollisionR27() {
    ASM(
        nofralloc;
        lis r12, frozenFrames@ha;
        lwz r12, frozenFrames@l(r12);
        add r27, r9, r12;
        blr;)
}
kmCall(0x8081be74, FreezeObjectCollisionR27);
kmCall(0x8081bfcc, FreezeObjectCollisionR27);
kmCall(0x8081c7f8, FreezeObjectCollisionR27);
kmCall(0x8081c988, FreezeObjectCollisionR27);

static asmFunc FreezeObjectCollisionR28() {
    ASM(
        nofralloc;
        lis r12, frozenFrames@ha;
        lwz r12, frozenFrames@l(r12);
        add r28, r9, r12;
        blr;)
}
kmCall(0x8081bcc4, FreezeObjectCollisionR28);
kmCall(0x8081bd9c, FreezeObjectCollisionR28);
kmCall(0x8081c5d0, FreezeObjectCollisionR28);
kmCall(0x8081c6e4, FreezeObjectCollisionR28);

}  // namespace TTPractice
}  // namespace Pulsar
