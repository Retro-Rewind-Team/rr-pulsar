#include <kamek.hpp>
#include <Gamemodes/PracticeMode/TTPracticeInternal.hpp>
#include <MarioKartWii/Audio/RSARPlayer.hpp>
#include <MarioKartWii/Input/ControllerHolder.hpp>
#include <MarioKartWii/Kart/KartManager.hpp>
#include <MarioKartWii/Kart/KartPhysics.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>

namespace Pulsar {
namespace TTPractice {

static const u32 KART_STATUS_IN_BULLET = 0x8000000;

enum RespawnInput {
    RESPAWN_INPUT_NONE,
    RESPAWN_INPUT_LOAD,
    RESPAWN_INPUT_SAVE
};

static RespawnInput GetStickRespawnInput(float x, float y) {
    if (y >= STICK_THRESHOLD && y >= x && y >= -x)
        return RESPAWN_INPUT_LOAD;
    if (-y >= STICK_THRESHOLD && -y >= x && -y >= -x)
        return RESPAWN_INPUT_SAVE;
    return RESPAWN_INPUT_NONE;
}

bool IsRespawnStickHeld(float x, float y) {
    return GetStickRespawnInput(x, y) != RESPAWN_INPUT_NONE;
}

// Wii Wheel: hold minus + 2 saves, minus + 1 loads. Nunchuck: D-pad down saves, up loads. Classic/GCN: right stick down saves, up loads
static RespawnInput GetRespawnInput(Item::Player &player) {
    Input::ControllerHolder &holder = player.GetControllerHolder();
    if (holder.curController != nullptr && holder.curController->GetType() == WHEEL) {
        const u16 buttons = holder.uiinputStates[0].rawButtons;
        if ((buttons & WHEEL_PRACTICE_BUTTON) == 0)
            return RESPAWN_INPUT_NONE;
        if ((buttons & WHEEL_LOAD_BUTTON) != 0)
            return RESPAWN_INPUT_LOAD;
        if ((buttons & WHEEL_SAVE_BUTTON) != 0)
            return RESPAWN_INPUT_SAVE;
        return RESPAWN_INPUT_NONE;
    }
    if (holder.curController != nullptr && holder.curController->GetType() == NUNCHUCK) {
        const u16 buttons = holder.uiinputStates[0].rawButtons;
        if ((buttons & WPAD::WPAD_BUTTON_DOWN) != 0)
            return RESPAWN_INPUT_SAVE;
        if ((buttons & WPAD::WPAD_BUTTON_UP) != 0)
            return RESPAWN_INPUT_LOAD;
        return RESPAWN_INPUT_NONE;
    }

    float x, y;
    if (!GetRightStick(player, x, y))
        return RESPAWN_INPUT_NONE;
    return GetStickRespawnInput(x, y);
}

// Returns true on the frame the input has been held long enough
bool UpdateHoldTimer(u16 &timer, bool isHeld) {
    if (!isHeld) {
        timer = 0;
        return false;
    }
    if (timer == RESPAWN_HOLD_FRAMES)
        return false;
    return ++timer == RESPAWN_HOLD_FRAMES;
}

template <class To, class From>
static void CopyRaceProgress(To &to, const From &from) {
    to.checkpoint = from.checkpoint;
    to.raceCompletion = from.raceCompletion;
    to.raceCompletionMax = from.raceCompletionMax;
    to.firstKcpLapCompletion = from.firstKcpLapCompletion;
    to.nextCheckpointLapCompletion = from.nextCheckpointLapCompletion;
    to.nextCheckpointLapCompletionMax = from.nextCheckpointLapCompletionMax;
    to.currentLap = from.currentLap;
    to.maxLap = from.maxLap;
    to.currentKCP = from.currentKCP;
    to.maxKCP = from.maxKCP;
}

static void ClearHitboxGroupMotion(Kart::HitboxGroup *hitboxGroup) {
    if (hitboxGroup == nullptr)
        return;

    const Vec3 zero(0.0f, 0.0f, 0.0f);
    hitboxGroup->collisionData.vel = zero;
    hitboxGroup->collisionData.movement = zero;
    hitboxGroup->collisionData.unknown_0x58 = zero;
    hitboxGroup->unknown_0x90 = 0;
    hitboxGroup->unknown_0x94 = 0.0f;
    hitboxGroup->unknown_0x98 = 0.0f;
    for (u16 i = 0; i < hitboxGroup->hitboxCount; ++i) {
        Kart::Hitbox &hitbox = hitboxGroup->hitboxes[i];
        hitbox.lastPosition = hitbox.position;
        hitbox.unknown_0x24 = zero;
    }
}

static void ClearKartMomentum(Kart::Player &kart, Kart::PhysicsHolder &physicsHolder) {
    const Vec3 zero(0.0f, 0.0f, 0.0f);

    Kart::Physics &physics = *physicsHolder.physics;
    physics.ResetSpeed();
    physics.speed0 = zero;
    physics.acceleration0 = zero;
    physics.unknown_0x8c = zero;
    physics.unknown_0x98 = zero;
    physics.rotVec0 = zero;
    physics.speed2 = zero;
    physics.rotVec1 = zero;
    physics.speed3 = zero;
    physics.speed = zero;
    physics.speedNorm = 0.0f;
    physics.rotVec2 = zero;
    physics.normalAcceleration = zero;
    physics.normalRotVec = zero;
    physics.engineSpeed = zero;
    physics.speed1Adj = zero;

    physicsHolder.position = physics.position;
    physicsHolder.unknown_0xcc[0] = zero;
    physicsHolder.unknown_0xcc[1] = zero;
    physicsHolder.unknown_0xcc[2] = zero;
    physicsHolder.speed = zero;
    physicsHolder.unknown_0xfc = 0.0f;
    ClearHitboxGroupMotion(physicsHolder.hitboxGroup);

    Kart::Pointers &pointers = kart.pointers;
    for (u16 i = 0; i < pointers.values->wheelCount0; ++i) {
        Kart::WheelPhysics *wheelPhysics = pointers.wheels[i]->wheelPhysics;
        wheelPhysics->unknown_0x2c = zero;
        wheelPhysics->lastPosDiff = zero;
        wheelPhysics->unknown_0x48 = zero;
        wheelPhysics->speed = zero;
        wheelPhysics->unknown_0x6c = zero;
        ClearHitboxGroupMotion(wheelPhysics->hitboxGroup);
    }

    Kart::Status &status = *pointers.kartStatus;
    status.bitfield0 &= ~(0x8000u | 0x800000u | 0x100000u | 0x2000000u | 0x8000000u | 0x40000000u | 0x80000000u);
    status.bitfield1 &= ~(0x200u | 0x800u | 0x2000u | 0x100000u);
    status.bitfield2 &= ~(0x1u | 0x2u | 0x400000u | KART_STATUS_IN_BULLET);
    status.airtime = 0;
    status.boostRampType = 0;
    status.jumpPadType = 0;
    status.bool_0x96 = false;
    status.bool_0x97 = false;

    Kart::Movement &movement = *pointers.kartMovement;
    movement.engineSpeed = 0.0f;
    movement.lastSpeed = 0.0f;
    movement.unknown_0x28 = 0.0f;
    movement.acceleration = 0.0f;
    movement.speedRatio = 0.0f;
    movement.speedRatioCapped = 0.0f;
    movement.dirDiff = zero;
    movement.outsideDriftLastDir = zero;
    movement.slipstreamCharge = 0;
    movement.unknown_0xf0 = 0.0f;
    movement.divingRot = 0.0f;
    movement.boostRot = 0.0f;
    movement.driftState = 0;
    movement.mtCharge = 0;
    movement.smtCharge = 0;
    movement.mtBoost = 0;
    movement.outsideDriftBonus = 0.0f;
    movement.boost.mtFrames = 0;
    movement.boost.mushroomBoostPanelFrames = 0;
    movement.boost.bulletFrames = 0;
    movement.boost.trickZipperFrames = 0;
    movement.boost.megaFrames = 0;
    movement.boost.types = 0;
    movement.boost.multiplier = 1.0f;
    movement.boost.acceleration = 0.0f;
    movement.boost.speedLimit = 0.0f;
    movement.zipperBoost = 0;
    movement.zipperBoostMax = 0;
    movement.mushroomBoost2 = 0;
    movement.jumpPadMinSpeed = 0.0f;
    movement.jumpPadMaxSpeed = 0.0f;
    movement.jumpPadProperties.minSpeed = 0.0f;
    movement.jumpPadProperties.maxSpeed = 0.0f;
    movement.jumpPadProperties.velY = 0.0f;
    movement.rampBoost = 0;
    movement.hopVelY = 0.0f;
    movement.hopPosY = 0.0f;
    movement.hopGravity = 0.0f;
    movement.drivingDirection = 0;
    movement.backwardsAllowCounter = 0;
    movement.specialFloor = 0;
    movement.rawTurn = 0.0f;
}

static void LoadRespawn(Kart::Player &kart, RaceinfoPlayer &raceinfoPlayer, const PlayerState &state) {
    if ((kart.pointers.kartStatus->bitfield2 & KART_STATUS_IN_BULLET) != 0)
        kart.pointers.kartKiller->CancelBullet();

    Kart::PhysicsHolder &physicsHolder = kart.GetPhysicsHolder();
    kart.SetKartPosition(state.savedPosition);
    kart.SetKartRotation(state.savedRotation);
    physicsHolder.physics->position = state.savedPosition;
    CopyRaceProgress(raceinfoPlayer, state.savedProgress);
    ClearKartMomentum(kart, physicsHolder);
    kart.UpdateCameraOnRespawn();
}

void UpdateRespawn(Item::Player &player) {
    PlayerState &state = playerStates[player.hudSlotId];
    Kart::Player &kart = *player.kartPlayer;
    if (kart.IsRespawning()) {
        state.saveTimer = 0;
        state.loadTimer = 0;
        return;
    }

    RaceinfoPlayer &raceinfoPlayer = *Raceinfo::sInstance->players[player.id];
    const RespawnInput input = GetRespawnInput(player);
    if (UpdateHoldTimer(state.saveTimer, input == RESPAWN_INPUT_SAVE)) {
        const Kart::Physics &physics = *kart.GetPhysicsHolder().physics;
        state.savedPosition = physics.position;
        state.savedRotation = physics.mainRot;
        CopyRaceProgress(state.savedProgress, raceinfoPlayer);
        state.hasSavedRespawn = true;
        Audio::RSARPlayer::sInstance->PlaySound(SOUND_ID_NEW_RECORD, 0);
    }
    if (UpdateHoldTimer(state.loadTimer, input == RESPAWN_INPUT_LOAD) && state.hasSavedRespawn)
        LoadRespawn(kart, raceinfoPlayer, state);
}

}  // namespace TTPractice
}  // namespace Pulsar
