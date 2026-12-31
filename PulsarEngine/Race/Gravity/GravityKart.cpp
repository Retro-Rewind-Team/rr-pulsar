#include <kamek.hpp>
#include <core/nw4r/ut/Misc.hpp>
#include <MarioKartWii/Kart/KartManager.hpp>
#include <MarioKartWii/Kart/KartLink.hpp>
#include <MarioKartWii/Kart/KartPointers.hpp>
#include <MarioKartWii/Kart/KartMovement.hpp>
#include <MarioKartWii/Kart/KartPhysics.hpp>
#include <MarioKartWii/Kart/KartStatus.hpp>
#include <MarioKartWii/Kart/KartNet.hpp>
#include <MarioKartWii/Kart/Hitbox.hpp>
#include <MarioKartWii/KMP/KMPManager.hpp>
#include <Race/Gravity/Gravity.hpp>
#include <Race/Gravity/GravityMath.hpp>

namespace Pulsar {
namespace Race {
namespace Gravity {

using namespace GMath;

static const u32 STATUS0_AIRTIME_OVER_20 = 0x8000;
static const u32 STATUS0_ON_GROUND = 0x40000;
static const u32 STATUS0_WHEELIE = 0x20000000;
static const u32 STATUS1_OVER_ZIPPER = 0x400;
static const u32 STATUS2_JUMP_PAD_NO_SUSPENSION = 0x00400000;

static const float RESPAWN_HEIGHT = 700.0f;

static inline float ClampBetween(float value, float min, float max) {
    if (value < min)
        value = min;
    else if (max < value)
        value = max;
    return value;
}

static float HeightAlongKartUp(const Kart::Link *kart, const Vec3 *vector) {
    const KartGravity &gravity = GetKartGravity(*kart);
    if (!gravity.isCustom)
        return vector->y;
    return HeightAlong(*vector, gravity.up);
}

class KartVectorsInFlatSpace {
public:
    explicit KartVectorsInFlatSpace(const KartGravity &gravity) : count(0) {
        flat.Init(gravity.up);
    }
    ~KartVectorsInFlatSpace() {
        for (u32 i = 0; i < count; ++i) flat.ToWorld(*vectors[i]);
    }
    void Turn(Vec3 &vector) {
        flat.ToFlat(vector);
        vectors[count++] = &vector;
    }

    FlatSpace flat;

private:
    static const u32 MAX_VECTORS = 4;
    Vec3 *vectors[MAX_VECTORS];
    u32 count;
};

static const u32 RIGID_BODY_VECTOR_COUNT = 9;

static void CollectRigidBodyVectors(Kart::Physics *physics, Vec3 **vectors) {
    vectors[0] = &physics->speed0;
    vectors[1] = &physics->acceleration0;
    vectors[2] = &physics->speed2;
    vectors[3] = &physics->speed3;
    vectors[4] = &physics->speed;
    vectors[5] = &physics->normalAcceleration;
    vectors[6] = &physics->engineSpeed;
    vectors[7] = &physics->top;
    vectors[8] = &physics->top2;
}

// the rigid body step applies gravity, speed limits and stabilization along y
static void RunRigidBodyStep(Kart::Physics *physics, float timeStep, float maxSpeed, bool isInAir) {
    const KartGravity *gravity = FindKartGravity(physics);
    if (gravity == nullptr || !gravity->isCustom) {
        physics->Update(isInAir, timeStep, maxSpeed);
        return;
    }

    FlatSpace flat;
    flat.Init(gravity->up);

    // integrate from the origin to avoid rounding the world position each frame
    Vec3 &position = physics->position;
    const Vec3 worldPosition = position;
    Set(position, 0.0f, 0.0f, 0.0f);

    Vec3 *vectors[RIGID_BODY_VECTOR_COUNT];
    CollectRigidBodyVectors(physics, vectors);
    for (u32 i = 0; i < RIGID_BODY_VECTOR_COUNT; ++i) flat.ToFlat(*vectors[i]);
    flat.BodyRotationToFlat(physics->mainRot);
    flat.BodyRotationToFlat(physics->fullRot);
    flat.TurnToFlat(physics->extraRot);

    float &gravityPull = physics->gravity;
    const float vanillaGravityPull = gravityPull;
    gravityPull = vanillaGravityPull * gravity->strength;

    physics->Update(isInAir, timeStep, maxSpeed);

    gravityPull = vanillaGravityPull;

    for (u32 i = 0; i < RIGID_BODY_VECTOR_COUNT; ++i) flat.ToWorld(*vectors[i]);
    flat.BodyRotationToWorld(physics->mainRot);
    flat.BodyRotationToWorld(physics->fullRot);
    flat.TurnToWorld(physics->extraRot);

    Vec3 moved = position;
    flat.ToWorld(moved);
    SetToSum(position, worldPosition, moved);
}
kmCall(0x8059fb5c, RunRigidBodyStep);  // Kart::Physics::calc -> Update

// the original store is disabled, so this also handles normal gravity
static void AddSuspensionLift(Kart::Physics *physics, const Vec3 *supportForce) {
    Vec3 &totalForce = physics->normalAcceleration;
    const KartGravity *gravity = FindKartGravity(physics);
    if (gravity == nullptr || !gravity->isCustom) {
        totalForce.y = totalForce.y + supportForce->y;
        return;
    }
    AddScaled(totalForce, gravity->up, HeightAlong(*supportForce, gravity->up));
}

// preserve r3-r7 and the unsaved link register in r0
static asmFunc AddSuspensionLiftHook() {
    ASM(
        nofralloc;
        stwu r1, -0x40(r1);
        mflr r12;
        stw r12, 0x3C(r1);
        stw r0, 0x38(r1);
        stw r3, 0x2C(r1);
        stw r4, 0x30(r1);
        stw r5, 0x34(r1);
        stw r6, 0x24(r1);
        stw r7, 0x28(r1);
        mr r4, r5;  // support force
        bl AddSuspensionLift;
        lwz r3, 0x2C(r1);
        lwz r4, 0x30(r1);
        lwz r5, 0x34(r1);
        lwz r6, 0x24(r1);
        lwz r7, 0x28(r1);
        lwz r0, 0x38(r1);
        lwz r12, 0x3C(r1);
        mtlr r12;
        addi r1, r1, 0x40;
        blr;)
}
kmCall(0x805b6158, AddSuspensionLiftHook);
kmWriteNop(0x805b619c);  // stfs normalAcceleration.y

static inline float SuspensionLiftAlongUp(const Vec3 &force, const Vec3 &up, const Vec3 &floorNormal) {
    const float forceAlongUp = HeightAlong(force, up);
    Vec3 forceAcrossUp = force;
    AddScaled(forceAcrossUp, up, -forceAlongUp);
    return forceAlongUp + Dot(forceAcrossUp, floorNormal) * Dot(floorNormal, up);
}

// project the lateral suspension force onto the floor normal before limiting lift
static void ApplySuspension(
  Kart::Physics *physics, const Vec3 *suspensionTop, Vec3 *supportForce, const Vec3 *suspensionForce, bool wheelieRot, Kart::Link *suspension, const Kart::HitboxGroup *wheelHitbox) {
    const KartGravity *gravity = FindKartGravity(physics);
    if (gravity != nullptr && gravity->isCustom) {
        const Vec3 &up = gravity->up;
        float lift = SuspensionLiftAlongUp(*suspensionForce, up, wheelHitbox->collisionData.floorNor);
        const float maxLift = suspension->GetStats().vertical_tilt;
        if (maxLift < lift)
            lift = maxLift;
        if (5.0f < HeightAlong(physics->speed0, up))
            lift = 0.0f;
        if ((suspension->pointers->kartStatus->bitfield2 & STATUS2_JUMP_PAD_NO_SUSPENSION) != 0)
            lift = 0.0f;
        SetScaled(*supportForce, up, lift);
    }
    physics->ApplyWheelSuspension(*suspensionTop, *supportForce, *suspensionForce, wheelieRot);
}

static asmFunc ApplySuspensionHook() {
    ASM(
        nofralloc;
        mr r8, r26;  // WheelPhysicsHolder
        mr r9, r31;  // wheel HitboxGroup
        b ApplySuspension;)
}
kmCall(0x8059a8c8, ApplySuspensionHook);

// follow road roll during wheelies and leave pitch to the suspension
static void UpdateBikeUp(Kart::Movement *movement) {
    Vec3 oldUp = movement->up;
    movement->UpdateUps();
    const u32 flags = movement->pointers->kartStatus->bitfield0;
    if ((flags & (STATUS0_ON_GROUND | STATUS0_WHEELIE)) != (STATUS0_ON_GROUND | STATUS0_WHEELIE) || !GetKartGravity(*movement).isCustom)
        return;

    Vec3 heading = movement->dir;
    if (!Normalize(heading))
        return;
    Vec3 newUp = movement->up;
    Flatten(oldUp, heading);
    Flatten(newUp, heading);
    if (!Normalize(oldUp) || !Normalize(newUp) || Dot(oldUp, newUp) <= 0.0f)
        return;

    Quat roll;
    RotationBetween(roll, oldUp, newUp, heading);
    Kart::Physics &physics = movement->GetPhysics();
    QuatMul(physics.mainRot, roll, physics.mainRot);
    QuatMul(physics.fullRot, roll, physics.fullRot);
}
kmCall(0x80578f30, UpdateBikeUp);

// recompute the final bike lean target relative to gravity
static void BikeLeanTarget(Kart::MovementBike *movement, float turn) {
    movement->Kart::MovementBike::UpdateKartRotationVector(turn);
    const KartGravity &gravity = GetKartGravity(*movement);
    if (!gravity.isCustom)
        return;
    Kart::Physics &physics = movement->GetPhysics();
    Vec3 &top2 = physics.top2;
    const Vec3 &up = movement->up;
    // leave top2 unchanged on zippers, half-pipes and reject roads
    if (top2.x == up.x && top2.y == up.y && top2.z == up.z)
        return;
    float progress = movement->speedRatioCapped * 2.0f;
    if (movement->engineSpeed < 0.0f)
        progress = 0.0f;
    if (1.0f < progress)
        progress = 1.0f;
    Vec3 leanTarget;
    MixDirections(leanTarget, up, gravity.up, progress);
    if (VANILLA_MIN_LENGTH_SQ < LengthSq(leanTarget)) {
        Normalize(leanTarget);
        top2 = leanTarget;
    } else {
        top2 = up;
    }
}
kmWritePointer(0x808b5d64, BikeLeanTarget);  // KartMoveBike vtables
kmWritePointer(0x808b5e4c, BikeLeanTarget);
kmWritePointer(0x808b5f34, BikeLeanTarget);

static void Hop(Kart::Movement *movement) {
    const KartGravity &gravity = GetKartGravity(*movement);
    if (!gravity.isCustom) {
        movement->Kart::Movement::Hop();
        return;
    }
    Kart::Physics &physics = movement->GetPhysics();
    Vec3 speed0 = physics.speed0;
    Vec3 normalAcceleration = physics.normalAcceleration;

    movement->Kart::Movement::Hop();

    Flatten(speed0, gravity.up);
    AddScaled(speed0, gravity.up, movement->hopVelY);
    physics.speed0 = speed0;
    Flatten(normalAcceleration, gravity.up);
    physics.normalAcceleration = normalAcceleration;
}
kmCall(0x80589414, Hop);  // KartMoveBike::Hop -> KartMove::Hop
kmCall(0x80589454, Hop);
kmWritePointer(0x808b5d78, Hop);  // KartMove vtables
kmWritePointer(0x808b5df0, Hop);
kmWritePointer(0x808b5f48, Hop);
kmWritePointer(0x808b5fc0, Hop);

static const float SLOW_REALIGN_RATE = 0.03f;
static const float SLOW_REALIGN_SNAP_ALIGNMENT = 0.99f;

static const float FAST_REALIGN_RATE = 0.12f;  // fraction of the remaining angle per frame
static const float FAST_REALIGN_MIN_STEP = 0.06f;  // radians
static const float FAST_REALIGN_DONE_ALIGNMENT = 0.9999f;

static void SlowRealignToward(Vec3 &direction, const Vec3 &target) {
    if (Dot(direction, target) <= SLOW_REALIGN_SNAP_ALIGNMENT) {
        direction.x = Lerp(direction.x, target.x, SLOW_REALIGN_RATE);
        direction.y = Lerp(direction.y, target.y, SLOW_REALIGN_RATE);
        direction.z = Lerp(direction.z, target.z, SLOW_REALIGN_RATE);
        direction.Normalize();
    } else {
        direction = target;
    }
}

static inline float FastRealignStep(float angleLeft) {
    float step = angleLeft * FAST_REALIGN_RATE;
    if (step < FAST_REALIGN_MIN_STEP)
        step = FAST_REALIGN_MIN_STEP;
    return step;
}

// follow the changing gravity direction until landing
static void FastRealignToward(Vec3 &direction, const Vec3 &target, const Vec3 &rollAxis) {
    float alignment = Dot(direction, target);
    if (alignment >= FAST_REALIGN_DONE_ALIGNMENT) {
        direction = target;
        return;
    }
    if (alignment < -1.0f)
        alignment = -1.0f;
    const float angleLeft = EGG::Math::Acos(alignment);
    const float step = FastRealignStep(angleLeft);
    if (step >= angleLeft) {
        direction = target;
        return;
    }
    BlendDirection(direction, direction, target, step / angleLeft, &rollAxis);
}

static void FastRealign(Kart::Movement *movement, const Vec3 &up) {
    Vec3 forward;
    movement->GetBodyMatCol2(forward);
    FastRealignToward(movement->smoothedUp, up, forward);
    FastRealignToward(movement->up, up, forward);
}

// a linear blend cannot turn between opposite directions, so roll around the forward axis
static void UpdateUpsWhileAirborne(Kart::Movement *movement) {
    const KartGravity &gravity = GetKartGravity(*movement);
    const Kart::Status *status = movement->pointers->kartStatus;
    if (IsRealigningInAir(movement->GetPlayerIdx())) {
        if ((status->bitfield1 & STATUS1_OVER_ZIPPER) == 0)
            FastRealign(movement, gravity.up);
        return;
    }
    if (!gravity.isCustom) {
        movement->Kart::Movement::UpdateUpsWhileAirborne();
        return;
    }
    if ((status->bitfield1 & STATUS1_OVER_ZIPPER) != 0)
        return;
    if ((status->bitfield0 & STATUS0_AIRTIME_OVER_20) == 0)
        return;
    SlowRealignToward(movement->smoothedUp, gravity.up);
    SlowRealignToward(movement->up, gravity.up);
}
kmWritePointer(0x808b5d60, UpdateUpsWhileAirborne);  // KartMove vtables
kmWritePointer(0x808b5dd8, UpdateUpsWhileAirborne);
kmWritePointer(0x808b5e48, UpdateUpsWhileAirborne);
kmWritePointer(0x808b5ec0, UpdateUpsWhileAirborne);
kmWritePointer(0x808b5f30, UpdateUpsWhileAirborne);
kmWritePointer(0x808b5fa8, UpdateUpsWhileAirborne);

static void TryStartJumpPad(Kart::Movement *movement, int type) {
    const KartGravity &gravity = GetKartGravity(*movement);
    if (!gravity.isCustom) {
        movement->TryStartJumpPad(type);
        return;
    }
    Kart::Physics &physics = movement->GetPhysics();
    KartVectorsInFlatSpace inFlat(gravity);
    inFlat.Turn(physics.speed0);
    inFlat.Turn(physics.normalAcceleration);
    inFlat.Turn(movement->dir);
    inFlat.Turn(movement->vel1Dir);
    movement->TryStartJumpPad(type);
}
kmCall(0x80578d94, TryStartJumpPad);
kmCall(0x80579298, TryStartJumpPad);
kmCall(0x80587914, TryStartJumpPad);

static void TryEndJumpPad(Kart::Movement *movement) {
    const KartGravity &gravity = GetKartGravity(*movement);
    if (!gravity.isCustom) {
        movement->TryEndJumpPad();
        return;
    }
    Kart::Physics &physics = movement->GetPhysics();
    KartVectorsInFlatSpace inFlat(gravity);
    inFlat.Turn(physics.speed0);
    movement->TryEndJumpPad();
}
kmCall(0x80578a3c, TryEndJumpPad);
kmCall(0x80578f38, TryEndJumpPad);

static void TrickSetAngle(Kart::Trick *trick, const Vec3 &left, Kart::TrickCategory trickCategory) {
    const KartGravity &gravity = GetKartGravity(*trick);
    if (!gravity.isCustom) {
        trick->SetAngle(left, trickCategory);
        return;
    }
    Kart::Movement *movement = &trick->GetMovement();
    KartVectorsInFlatSpace inFlat(gravity);
    Vec3 leftInFlat = left;
    inFlat.flat.ToFlat(leftInFlat);
    inFlat.Turn(movement->dir);
    inFlat.Turn(movement->vel1Dir);
    trick->SetAngle(leftInFlat, trickCategory);
}
kmCall(0x80575f24, TrickSetAngle);  // KartJump::start
kmCall(0x80576794, TrickSetAngle);

// landing slowdown reads velocity.y in f1 and still needs f0
static asmFunc LandingFallSpeedHook() {
    ASM(
        nofralloc;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        stfs f0, 0x10(r1);
        mr r4, r3;  // velocity
        mr r3, r29;  // Kart::Movement
        bl HeightAlongKartUp;
        lfs f0, 0x10(r1);
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x8057ba38, LandingFallSpeedHook);

static void CapEngineClimbSpeed(const Kart::Link *kart, Vec3 *engineVelocity, float cap) {
    const KartGravity &gravity = GetKartGravity(*kart);
    if (!gravity.isCustom) {
        if (cap < engineVelocity->y)
            engineVelocity->y = cap;
        return;
    }
    const float climbSpeed = HeightAlong(*engineVelocity, gravity.up);
    if (cap < climbSpeed)
        AddScaled(*engineVelocity, gravity.up, cap - climbSpeed);
}

// the capped vector is at 0x18(r1). f1 holds the cap and f27 receives the final y
static asmFunc CapEngineClimbSpeedHook() {
    ASM(
        nofralloc;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        mr r3, r29;  // Kart::Movement
        addi r4, r1, 0x38;
        bl CapEngineClimbSpeed;
        lfs f27, 0x3C(r1);
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x8057c240, CapEngineClimbSpeedHook);
kmWriteNop(0x8057c244);
kmWriteNop(0x8057c248);
kmWriteNop(0x8057c24c);

static const float SLOPE_ROLL_MAX_SPEED = 30.0f;
static const float SLOPE_ROLL_MAX_STEEPNESS = 2.0f;
static const float SLOPE_ROLL_MAX_DOWNHILL = 0.5f;

static void RollDownSlopes(Kart::Movement *movement) {
    const KartGravity &gravity = GetKartGravity(*movement);
    if (!gravity.isCustom) {
        movement->ApplySlopeRoll();
        return;
    }
    float &speed = movement->engineSpeed;
    float speedChange = 0.0f;
    const float uprightness = HeightAlong(movement->smoothedUp, gravity.up);
    if (nw4r::ut::Abs(speed) < SLOPE_ROLL_MAX_SPEED && 0.0f < uprightness && 0.0f < 1.0f - uprightness) {
        float steepness = (1.0f - uprightness) * 2.0f;
        if (SLOPE_ROLL_MAX_STEEPNESS < steepness)
            steepness = SLOPE_ROLL_MAX_STEEPNESS;
        Vec3 front;
        movement->GetBodyMatCol2(front);
        const float noseDownhill = ClampBetween(-HeightAlong(front, gravity.up), -SLOPE_ROLL_MAX_DOWNHILL, SLOPE_ROLL_MAX_DOWNHILL);
        speedChange = steepness * noseDownhill;
    }
    speed = speed + speedChange;
}
kmCall(0x8057c1f0, RollDownSlopes);

static float WallHitSpeedFactor(Kart::Movement *movement, float *out) {
    const KartGravity &gravity = GetKartGravity(*movement);
    if (!gravity.isCustom)
        return movement->ComputeWallCollisionSpeedFactor(out);
    FlatSpace flat;
    flat.Init(gravity.up);
    Vec3 &wallNormal = movement->GetPhysicsHolderCollisionData().unknown_0x1c;
    Vec3 &lastDir = movement->lastDir;
    const Vec3 savedWallNormal = wallNormal;
    const Vec3 savedLastDir = lastDir;
    flat.ToFlat(wallNormal);
    flat.ToFlat(lastDir);
    const float factor = movement->ComputeWallCollisionSpeedFactor(out);
    wallNormal = savedWallNormal;
    lastDir = savedLastDir;
    return factor;
}
kmCall(0x8057bef8, WallHitSpeedFactor);

// dive reads the forward vector at 0x20(r1)
static asmFunc DiveNoseHeightHook() {
    ASM(
        nofralloc;
        stwu r1, -0x10(r1);
        mflr r0;
        stw r0, 0x14(r1);
        mr r3, r29;  // Kart::Movement
        addi r4, r1, 0x30;
        bl HeightAlongKartUp;
        lwz r0, 0x14(r1);
        mtlr r0;
        addi r1, r1, 0x10;
        blr;)
}
kmCall(0x80586c88, DiveNoseHeightHook);

// preserve f0 across the wheelie speed check
static asmFunc WheelieClimbHeightHook() {
    ASM(
        nofralloc;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        stfs f0, 0x10(r1);
        mr r3, r29;
        addi r4, r29, 0x74;  // Kart::Movement::vel1Dir
        bl HeightAlongKartUp;
        lfs f0, 0x10(r1);
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x80588690, WheelieClimbHeightHook);

static void LowerRespawningKart(const Kart::Link *kart, Vec3 *position, float amount, float positionY) {
    const KartGravity &gravity = GetKartGravity(*kart);
    if (!gravity.isCustom) {
        position->y = positionY - amount;
        return;
    }
    AddScaled(*position, gravity.up, -amount);
}

// the respawn position is at 0x8(r1). the following y store is disabled
static asmFunc LowerRespawningKartHook() {
    ASM(
        nofralloc;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        stw r3, 0x10(r1);
        fmr f2, f0;
        mr r3, r30;  // Kart::Movement
        addi r4, r1, 0x28;
        bl LowerRespawningKart;
        lwz r3, 0x10(r1);
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x80579bd0, LowerRespawningKartHook);
kmWriteNop(0x80579bd4);  // stfs pos.y

static void SinkKart(const Kart::Link *kart, Vec3 *position, float amount, float vanillaY) {
    const KartGravity &gravity = GetKartGravity(*kart);
    if (!gravity.isCustom) {
        position->y = vanillaY;
        return;
    }
    *position = kart->GetPhysics().position;
    AddScaled(*position, gravity.up, -amount);
}

// quicksand already stored x and z at 0x14 and 0x1c(r1)
static asmFunc SinkKartHook() {
    ASM(
        nofralloc;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        stw r3, 0x10(r1);
        fmr f2, f0;
        mr r3, r29;  // Kart::Movement
        addi r4, r1, 0x34;
        bl SinkKart;
        lwz r3, 0x10(r1);
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x80579e10, SinkKartHook);

static const float RADIANS_TO_DEGREES = 57.29578f;

static inline float ClampToUnit(float value) {
    if (value > 1.0f)
        value = 1.0f;
    if (value < -1.0f)
        value = -1.0f;
    return value;
}

// inverse of setrpy in degrees
static void RotationToRespawnAngles(const Quat &rotation, Vec3 &anglesDegrees) {
    const float sinAboutY = ClampToUnit(2.0f * (rotation.w * rotation.y - rotation.z * rotation.x));
    // at gimbal lock combine the x and z rotations into z
    if (sinAboutY >= 0.99999f || sinAboutY <= -0.99999f) {
        const float sign = (sinAboutY > 0.0f) ? 1.0f : -1.0f;
        anglesDegrees.x = 0.0f;
        anglesDegrees.y = 90.0f * sign;
        anglesDegrees.z = -2.0f * sign * EGG::Math::Atan2(rotation.x, rotation.w) * RADIANS_TO_DEGREES;
        return;
    }
    anglesDegrees.x = EGG::Math::Atan2(2.0f * (rotation.w * rotation.x + rotation.y * rotation.z), 1.0f - 2.0f * (rotation.x * rotation.x + rotation.y * rotation.y)) * RADIANS_TO_DEGREES;
    anglesDegrees.y = EGG::Math::Asin(sinAboutY) * RADIANS_TO_DEGREES;
    anglesDegrees.z = EGG::Math::Atan2(2.0f * (rotation.w * rotation.z + rotation.x * rotation.y), 1.0f - 2.0f * (rotation.y * rotation.y + rotation.z * rotation.z)) * RADIANS_TO_DEGREES;
}

// wall respawns need the full point rotation
static void RespawnPointPose(const KMP::Holder<JGPT> *point, const Vec3 &vanillaAngles, Quat &rotation, Vec3 &forward, Vec3 &pointUp) {
    const Vec3 &anglesDegrees = (point != nullptr && point->raw != nullptr) ? point->raw->rotation : vanillaAngles;
    const Vec3 anglesRadians(anglesDegrees.x / RADIANS_TO_DEGREES, anglesDegrees.y / RADIANS_TO_DEGREES, anglesDegrees.z / RADIANS_TO_DEGREES);
    rotation.SetRPY(anglesRadians);
    QuatRotate(forward, rotation, WorldForward());
    QuatRotate(pointUp, rotation, WorldUp());
}

// both the slot and the spawn position above it must agree with the point gravity
static bool TurnRespawnSlot(const Vec3 &base, const Vec3 &baseUp, const Quat &tilt, const Vec3 &vanillaSlot, Vec3 &slot) {
    Vec3 spread;
    Sub(spread, vanillaSlot, base);
    QuatRotate(spread, tilt, spread);
    SetToSum(slot, base, spread);
    Vec3 slotUp;
    float strength;
    if (!SampleGravityAt(slot, slotUp, strength) || Dot(slotUp, baseUp) <= 0.0f)
        return false;
    Vec3 lifted = slot;
    AddScaled(lifted, slotUp, RESPAWN_HEIGHT);
    Vec3 liftedUp;
    return SampleGravityAt(lifted, liftedUp, strength) && Dot(liftedUp, baseUp) > 0.0f;
}

// rotate the entire grid together or keep all original slots to prevent overlaps
static void RespawnSlot(KMP::Holder<JGPT> *point, Vec3 &position, u8 playerIdx) {
    point->GetPosition(position, playerIdx);
    if (point->raw == nullptr)
        return;
    const Vec3 &base = point->raw->position;
    Vec3 fieldUp;
    float strength;
    if (!SampleGravityAt(base, fieldUp, strength))
        return;
    Quat rotation, tilt;
    Vec3 forward, pointUp;
    RespawnPointPose(point, point->raw->rotation, rotation, forward, pointUp);
    RotationBetween(tilt, pointUp, fieldUp, forward);  // upside down rolls around the kart's forward

    Vec3 mine;
    for (u8 i = 0; i < MAX_PLAYERS; ++i) {
        Vec3 vanillaSlot, slot;
        point->GetPosition(vanillaSlot, i);
        if (!TurnRespawnSlot(base, fieldUp, tilt, vanillaSlot, slot))
            return;
        if (i == playerIdx)
            mine = slot;
    }
    if (playerIdx < MAX_PLAYERS)
        position = mine;
}
kmCall(0x80584388, RespawnSlot);  // KartMove::respawn

// reuse the point in r30 because battle can choose a different point on each lookup
static void RespawnSetInitialPhysics(Kart::Movement *movement, const Vec3 *position, const Vec3 *angles, const KMP::Holder<JGPT> *point) {
    SnapToFieldNextFrame(movement->GetPlayerIdx());
    Vec3 slot = *position;
    slot.y -= RESPAWN_HEIGHT;
    Vec3 fieldUp;
    float strength;
    if (!SampleGravityAt(slot, fieldUp, strength)) {
        movement->SetInitialPhysicsValues(*position, *angles);
        return;
    }
    Quat pointRotation, tilt, rotation;
    Vec3 forward, pointUp;
    RespawnPointPose(point, *angles, pointRotation, forward, pointUp);
    RotationBetween(tilt, pointUp, fieldUp, forward);
    QuatMul(rotation, tilt, pointRotation);
    Vec3 newAngles;
    RotationToRespawnAngles(rotation, newAngles);
    AddScaled(slot, fieldUp, RESPAWN_HEIGHT);
    movement->SetInitialPhysicsValues(slot, newAngles);
}

static asmFunc RespawnSetInitialPhysicsHook() {
    ASM(
        nofralloc;
        mr r6, r30;  // the JGPT holder
        b RespawnSetInitialPhysics;)
}
kmCall(0x80584410, RespawnSetInitialPhysicsHook);  // KartMove::respawn

// preserve the synced body up when a remote kart teleports
static void NetSetMovementParams(Kart::KartNetReceiver *receiver, const Kart::VehicleMovementParams &params) {
    receiver->SetVehicleMovementParams(params);
    SnapToFieldNextFrame(receiver->GetPlayerIdx());
    Vec3 fieldUp;
    float strength;
    if (!SampleGravityAt(receiver->GetPosition(), fieldUp, strength) || IsWorldUp(fieldUp))
        return;
    Kart::Movement &movement = receiver->GetMovement();
    Vec3 worldUp = WorldUp();
    Vec3 bodyUp;
    QuatRotate(bodyUp, receiver->GetPhysics().mainRot, worldUp);
    movement.up = bodyUp;
    movement.smoothedUp = bodyUp;
}
kmCall(0x8058be68, NetSetMovementParams);
kmCall(0x8058beb0, NetSetMovementParams);
kmCall(0x8058c010, NetSetMovementParams);
kmCall(0x8058c3fc, NetSetMovementParams);

// trigger the regular fall check for karts that miss the kill plane
static const Vec3 sPositionBelowKillPlane(0.0f, -1.0f, 0.0f);

static const Vec3 &PositionForFallCheck(const Kart::Link &kart) {
    if (HasFallenOutOfField(kart.GetPlayerIdx()))
        return sPositionBelowKillPlane;
    return kart.GetPosition();
}
kmCall(0x80573f00, PositionForFallCheck);  // the getPos call in calcBeforeRespawn, r3 is the Link inside KartCollide

// driver lean reads only the vertical components of the body axes and velocity
static void LeanVectorToFlat(const Kart::Link *kart, Vec3 &vector) {
    const KartGravity &gravity = GetKartGravity(*kart);
    if (!gravity.isCustom)
        return;
    FlatSpace flat;
    flat.Init(gravity.up);
    flat.ToFlat(vector);
}

static void LeanBodyRight(const Kart::Link *kart, Vec3 *out) {
    kart->GetBodyMatCol0(*out);
    LeanVectorToFlat(kart, *out);
}
kmCall(0x807ce2c4, LeanBodyRight);

static void LeanBodyFront(const Kart::Link *kart, Vec3 *out) {
    kart->GetBodyMatCol2(*out);
    LeanVectorToFlat(kart, *out);
}
kmCall(0x807ce2dc, LeanBodyFront);

static Vec3 sLeanVelocityInFlat;
static const Vec3 *LeanVelocity(const Kart::Link *kart) {
    const Vec3 *velocity = &kart->GetSpeed();
    if (!GetKartGravity(*kart).isCustom)
        return velocity;
    sLeanVelocityInFlat = *velocity;
    LeanVectorToFlat(kart, sLeanVelocityInFlat);
    return &sLeanVelocityInFlat;
}
kmCall(0x807d8af0, LeanVelocity);

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar
