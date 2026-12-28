#include <kamek.hpp>
#include <MarioKartWii/Kart/KartManager.hpp>
#include <MarioKartWii/Kart/KartLink.hpp>
#include <MarioKartWii/Kart/KartPointers.hpp>
#include <MarioKartWii/Kart/KartStatus.hpp>
#include <MarioKartWii/Kart/KartDamage.hpp>
#include <MarioKartWii/Kart/KartCollision.hpp>
#include <MarioKartWii/Kart/KartPhysics.hpp>
#include <MarioKartWii/Kart/KartMovement.hpp>
#include <MarioKartWii/Kart/Hitbox.hpp>
#include <Race/Gravity/Gravity.hpp>
#include <Race/Gravity/GravityMath.hpp>

namespace Pulsar {
namespace Race {
namespace Gravity {

using namespace GMath;

static const u32 STATUS_FIRST_FRAME_ON_GROUND = 0x200;
static const u32 COLLISION_TYPE_FLOOR = 0x1;

static const float BIG_KNOCKBACK_BOUNCE_SPEED = 25.0f;
static const float POW_KICK_SPEED = 20.0f;
static const float LAUNCH_KICK_SPEED = 60.0f;

// sentinel for detecting writes to launch velocity
static const float SPEED_NOT_WRITTEN_MARKER = -12345.5f;

static const float SMALL_BOUNCE_SPEED = 10.0f;

static const float HWG_MIN_RISE = 1.0f;
static const float HWG_MIN_STEEPNESS = 0.8f;
static const float HWG_MIN_WALL_FLATNESS = 0.85f;
static const float HWG_MIN_PUSH_LENGTH = 0.05f;

static void MoveUpwardKickOntoUp(Kart::Link &kart, const Vec3 &up, float amount) {
    Vec3 &speed0 = kart.GetPhysics().speed0;
    speed0.y -= amount;
    AddScaled(speed0, up, amount);
}

static void ApplyKnockback(Kart::Damage *damage, Kart::Damage::SpinType type, float horizontal, float kartVertical, float bikeVertical, float spinCount) {
    damage->ApplyKnockback(type, horizontal, kartVertical, bikeVertical, spinCount);
    const KartGravity &gravity = GetKartGravity(*damage);
    if (gravity.isCustom)
        MoveUpwardKickOntoUp(*damage, gravity.up, damage->IsBike() ? bikeVertical : kartVertical);
}
kmCall(0x80568694, ApplyKnockback);  // shell / FIB
kmCall(0x80568750, ApplyKnockback);  // star
kmCall(0x80568cf0, ApplyKnockback);  // chomp
kmCall(0x80568fdc, ApplyKnockback);  // car
kmCall(0x8056905c, ApplyKnockback);  // bullet

static bool UpdateBigKnockback(Kart::Damage *damage) {
    const KartGravity &gravity = GetKartGravity(*damage);
    if (!gravity.isCustom)
        return damage->UpdateBigKnockbackDamage();

    const bool bouncesThisFrame = (damage->pointers->kartStatus->bitfield0 & STATUS_FIRST_FRAME_ON_GROUND) != 0 && damage->unknown_0x78 == 0;
    Vec3 &speed0 = damage->GetPhysics().speed0;
    const Vec3 speedBefore = speed0;
    const bool isDone = damage->UpdateBigKnockbackDamage();
    if (bouncesThisFrame) {
        speed0 = speedBefore;
        Flatten(speed0, gravity.up);
        AddScaled(speed0, gravity.up, BIG_KNOCKBACK_BOUNCE_SPEED);
    }
    return isDone;
}
kmWritePointer(0x808b4e50, UpdateBigKnockback);  // chomp
kmWritePointer(0x808b4e68, UpdateBigKnockback);  // bullet

// battle royale owns the damage slot, so adjust the impulse on the following call
static u8 MovePOWKickOntoUp(Kart::Damage *damage) {
    const KartGravity &gravity = GetKartGravity(*damage);
    if (gravity.isCustom)
        MoveUpwardKickOntoUp(*damage, gravity.up, POW_KICK_SPEED);
    return damage->GetPlayerIdx();
}
kmCall(0x80568148, MovePOWKickOntoUp);

// battle royale also hooks launch damage, so adjust the velocity and saved height on the last call
static void MoveLaunchOntoUp(Kart::Damage *damage) {
    damage->UpdateCameraOnExplosion();
    const KartGravity &gravity = GetKartGravity(*damage);
    if (!gravity.isCustom)
        return;
    MoveUpwardKickOntoUp(*damage, gravity.up, LAUNCH_KICK_SPEED);
    const float height = HeightAlong(damage->GetPosition(), gravity.up);
    damage->unknown_0xfc = height;
    damage->unknown_0x88 = height;
}
kmCall(0x80569274, MoveLaunchOntoUp);

// only the vertical components are used during launch
static bool UpdateLaunchDamage(Kart::Damage *damage) {
    const KartGravity &gravity = GetKartGravity(*damage);
    if (!gravity.isCustom)
        return damage->UpdateLaunchDamage();

    const Vec3 &position = damage->GetPosition();
    float &startHeight = damage->unknown_0xfc;
    Vec3 &movementUp = damage->GetMovement().up;
    Vec3 &speed0 = damage->GetPhysics().speed0;
    const float savedStartHeight = startHeight;
    const float savedMovementUpY = movementUp.y;
    const Vec3 savedSpeed0 = speed0;

    startHeight += position.y - HeightAlong(position, gravity.up);
    movementUp.y = HeightAlong(movementUp, gravity.up);
    speed0.y = HeightAlong(savedSpeed0, gravity.up);
    speed0.x = SPEED_NOT_WRITTEN_MARKER;

    const bool isDone = damage->UpdateLaunchDamage();

    startHeight = savedStartHeight;
    movementUp.y = savedMovementUpY;
    if (speed0.x == SPEED_NOT_WRITTEN_MARKER)
        speed0 = savedSpeed0;
    else {
        const float upSpeed = speed0.y;
        Set(speed0, 0.0f, 0.0f, 0.0f);
        AddScaled(speed0, gravity.up, upSpeed);
    }
    return isDone;
}
kmWritePointer(0x808b4e74, UpdateLaunchDamage);  // explosion
kmWritePointer(0x808b4e80, UpdateLaunchDamage);  // cataquack

static bool UpdateSquishDamage(Kart::Damage *damage) {
    const KartGravity &gravity = GetKartGravity(*damage);
    if (!gravity.isCustom)
        return damage->UpdateSquishDamage();

    Vec3 &speed0 = damage->GetPhysics().speed0;
    const Vec3 speedBefore = speed0;
    const bool isDone = damage->UpdateSquishDamage();
    speed0 = speedBefore;
    if (HeightAlong(speed0, gravity.up) > 0.0f)
        Flatten(speed0, gravity.up);
    return isDone;
}
kmWritePointer(0x808b4eb0, UpdateSquishDamage);  // thwomp
kmWritePointer(0x808b4ebc, UpdateSquishDamage);  // mega
kmWritePointer(0x808b4ec8, UpdateSquishDamage);  // car
kmWritePointer(0x808b4ee0, UpdateSquishDamage);  // respawn

// side = perpInPlane(normalise(hitDepth), smoothedUp), falls back to world up
static void ApplyDrivingDirKnockback(Kart::Damage *damage) {
    const KartGravity &gravity = GetKartGravity(*damage);
    if (!gravity.isCustom) {
        damage->Kart::Damage::ApplyDrivingDirKnockback();
        return;
    }
    Vec3 &hitDepth = damage->unknown_0x30;
    Vec3 &side = damage->unknown_0x10;
    hitDepth.NormalizeAndGetNorm();
    side = Vec3::PerpInPlane(hitDepth, damage->GetMovement().smoothedUp, true);
    if (LengthSq(side) <= VANILLA_MIN_LENGTH_SQ)
        side = gravity.up;
}
kmWritePointer(0x808b5020, ApplyDrivingDirKnockback);
kmWritePointer(0x808b5000, ApplyDrivingDirKnockback);
kmWritePointer(0x808b4fe0, ApplyDrivingDirKnockback);

// side = sign * perpInPlane(normalise(EY x translation), smoothedUp), falls back to world up,
// sign = (translation x side).y > 0 ? 1 : -1
static void ApplySidewaysKnockback(Kart::Damage *damage) {
    const KartGravity &gravity = GetKartGravity(*damage);
    if (!gravity.isCustom) {
        damage->Kart::Damage::ApplySidewaysKnockback();
        return;
    }
    damage->ApplyDrivingDirKnockback();  // virtual, like vanilla

    const Vec3 &hitTranslation = damage->unknown_0x48;
    Vec3 &side = damage->unknown_0x10;
    Vec3 turnOfHit;
    Cross(turnOfHit, hitTranslation, side);
    const float hitSideSign = HeightAlong(turnOfHit, gravity.up) > 0.0f ? 1.0f : -1.0f;
    Vec3 sidewaysToHit;
    Cross(sidewaysToHit, gravity.up, hitTranslation);
    sidewaysToHit.NormalizeAndGetNorm();
    side = Vec3::PerpInPlane(sidewaysToHit, damage->GetMovement().smoothedUp, true);
    if (LengthSq(side) > VANILLA_MIN_LENGTH_SQ)
        Scale(side, hitSideSign);
    else
        side = gravity.up;
}
kmWritePointer(0x808b5024, ApplySidewaysKnockback);
kmWritePointer(0x808b5004, ApplySidewaysKnockback);
kmWritePointer(0x808b4fe4, ApplySidewaysKnockback);

// f0, f3 and f2 hold the cross product components at the spin direction check
static float ObjectSpinSignAlongUp(const Kart::Collision *collision, float crossX, float crossZ, float crossY) {
    const KartGravity &gravity = GetKartGravity(*collision);
    if (!gravity.isCustom)
        return crossY;
    return crossX * gravity.up.x + crossY * gravity.up.y + crossZ * gravity.up.z;
}

asmFunc ObjectSpinSign() {
    ASM(nofralloc;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        stfs f2, 0x8(r1);  // cross.z gets stored right after this
        fmr f1, f0;
        mr r3, r16;  // Kart::Collision
        bl ObjectSpinSignAlongUp;
        fmr f3, f1;
        lfs f2, 0x8(r1);
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        fcmpo cr0, f3, f29;  // original instruction
        blr;)
}
kmCall(0x805723b0, ObjectSpinSign);

// Kart bumps roll the other kart by the sign of cross(push, zAxis).y, replaces lfs f1, 0x18(r1)
static float BumpRollSignAlongUp(const Kart::Link *bumpedKart, const Vec3 *cross) {
    const KartGravity &gravity = GetKartGravity(*bumpedKart);
    return gravity.isCustom ? HeightAlong(*cross, gravity.up) : cross->y;
}

asmFunc BumpRollSign() {
    ASM(nofralloc;
        addi r4, r1, 0x14;  // cross
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        mr r3, r28;  // the kart that got bumped
        bl BumpRollSignAlongUp;
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x8057113c, BumpRollSign);

// the next two loads add 0x4130 to r5 to address the up vector
static const Vec3 *UpForSoftWallCheck(const Kart::Link *kart) {
    const KartGravity &gravity = GetKartGravity(*kart);
    return gravity.isCustom ? &gravity.up : static_cast<const Vec3 *>(&EGG::Vector3f::ey);
}

asmFunc SoftWallDriftUp() {
    ASM(nofralloc;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        stw r3, 0x8(r1);  // x axis, still needed after this
        mr r3, r29;  // Kart::Sub
        bl UpForSoftWallCheck;
        subi r5, r3, 0x4130;
        lwz r3, 0x8(r1);
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x80596a1c, SoftWallDriftUp);

// Side wall bounce = strength * (right.x, 0, right.z)
static void FlatWallBounce(const Kart::Link *kart, const Vec3 *right, Vec3 *bounce, float strength) {
    const KartGravity &gravity = GetKartGravity(*kart);
    if (!gravity.isCustom)
        return;
    Vec3 flatRight = *right;
    Flatten(flatRight, gravity.up);
    SetScaled(*bounce, flatRight, strength);
}

asmFunc WallBounce() {
    ASM(nofralloc;
        stfs f0, 0x88(r1);  // original instruction (bounce.z)
        addi r4, r1, 0x8c;  // right
        addi r5, r1, 0x80;  // bounce
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        fmr f1, f3;  // strength
        mr r3, r28;  // Kart::Sub
        bl FlatWallBounce;
        mr r3, r28;  // the next call wants r28 in r3
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x8059707c, WallBounce);

// detect upward motion into a nearly horizontal wall
static bool IsHorizontalWallGlitch(Kart::Status *status, Kart::HitboxGroup *bodyHitboxes, const Vec3 &up, Vec3 *wallPush) {
    const Vec3 movement = bodyHitboxes->collisionData.movement;
    Vec3 &wallNormal = bodyHitboxes->collisionData.unknown_0x1c;

    if (!(HeightAlong(movement, up) > HWG_MIN_RISE))
        return false;
    Vec3 moveDir = movement;
    moveDir.NormalizeAndGetNorm();
    const float moveDirUp = HeightAlong(moveDir, up);
    if (!(moveDirUp > HWG_MIN_STEEPNESS))
        return false;
    const float wallUp = HeightAlong(wallNormal, up);
    if (!(wallUp > HWG_MIN_WALL_FLATNESS))
        return false;
    // Dot of the two laid flat, below 0 means the kart moves into the wall
    const float flatMoveIntoWall = Dot(moveDir, wallNormal) - moveDirUp * wallUp;
    if (!(flatMoveIntoWall < 0.0f)) {
        if (!(status->link->GetCollision().smallestProjOfDifferentWallTris >= 1.0f))
            return false;
    }
    Flatten(wallNormal, up);
    wallNormal.NormalizeAndGetNorm();
    status->unknown_0xa8 = wallNormal;
    Vec3 push = wallNormal;
    Flatten(push, up);
    if (EGG::Math::Sqrt(LengthSq(push)) < HWG_MIN_PUSH_LENGTH) {
        push = moveDir;
        Flatten(push, up);
    }
    *wallPush = push;
    return true;
}

// return zero after the local check to skip the world y check
static float HwgRise(Kart::Status *status, Kart::HitboxGroup *bodyHitboxes, Vec3 *wallPush, u32 *isHwg) {
    const KartGravity &gravity = GetKartGravity(*status->link);
    if (!gravity.isCustom)
        return bodyHitboxes->collisionData.movement.y;
    if (IsHorizontalWallGlitch(status, bodyHitboxes, gravity.up, wallPush))
        *isHwg = 1;
    return 0.0f;
}

asmFunc Hwg() {
    ASM(nofralloc;
        addi r5, r1, 0x2c;  // vanilla's wall push direction
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        stw r21, 0x8(r1);  // vanilla's hwg flag
        addi r6, r1, 0x8;
        mr r3, r20;  // Kart::Status
        mr r4, r31;  // body HitboxGroup
        bl HwgRise;
        lwz r21, 0x8(r1);
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x8059524c, Hwg);

// Vertical speed while airborne, replaces lfs f2, 0x4(r3) (velocity.y)
static float AirSpeedAlongUp(const Kart::Status *status, const Vec3 *velocity) {
    const KartGravity &gravity = GetKartGravity(*status->link);
    return gravity.isCustom ? HeightAlong(*velocity, gravity.up) : velocity->y;
}

asmFunc AirSpeedHeight() {
    ASM(nofralloc;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        mr r4, r3;  // velocity
        mr r3, r20;  // Kart::Status
        bl AirSpeedAlongUp;
        fmr f2, f1;
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x80595890, AirSpeedHeight);

// return zero to avoid adding the vertical engine speed twice
static float BodyFloorEngineSpeed(const Kart::Physics *physics, Kart::CollisionData *collisionData) {
    const KartGravity *gravity = FindKartGravity(physics);
    if (gravity == nullptr || !gravity->isCustom)
        return physics->engineSpeed.y;
    const float engineUpSpeed = HeightAlong(physics->engineSpeed, gravity->up);
    if (engineUpSpeed > 0.0f)
        AddScaled(collisionData->vel, gravity->up, engineUpSpeed);
    return 0.0f;
}

asmFunc BodyFloorSpeed() {
    ASM(nofralloc;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        stw r3, 0x8(r1);  // vanilla still needs r3 and f2 (vel.y)
        stfs f2, 0xc(r1);
        mr r3, r30;  // Kart::Physics
        mr r4, r31;  // CollisionData
        bl BodyFloorEngineSpeed;
        lfs f2, 0xc(r1);
        lwz r3, 0x8(r1);
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x805b6f08, BodyFloorSpeed);

// both soft wall probes read height minus radius. preserve f1, r3 and r5-r8
static float HitboxHeightAlongUp(const Kart::Collision *collision, const Kart::Hitbox *hitbox) {
    const KartGravity &gravity = GetKartGravity(*collision);
    return gravity.isCustom ? HeightAlong(hitbox->position, gravity.up) : hitbox->position.y;
}

asmFunc HitboxHeight() {
    ASM(nofralloc;
        stwu r1, -0x30(r1);
        mflr r0;
        stw r0, 0x34(r1);
        stw r3, 0x8(r1);
        stfs f1, 0xc(r1);
        stw r5, 0x10(r1);
        stw r6, 0x14(r1);
        stw r7, 0x18(r1);
        stw r8, 0x1c(r1);
        mr r3, r27;  // Kart::Collision
        bl HitboxHeightAlongUp;
        fmr f0, f1;
        lfs f1, 0xc(r1);
        lwz r3, 0x8(r1);
        lwz r5, 0x10(r1);
        lwz r6, 0x14(r1);
        lwz r7, 0x18(r1);
        lwz r8, 0x1c(r1);
        lwz r0, 0x34(r1);
        mtlr r0;
        addi r1, r1, 0x30;
        blr;)
}

asmFunc SoftWallHitboxHeight() {
    ASM(nofralloc;
        mr r4, r5;  // hitbox
        b HitboxHeight;)
}
kmCall(0x8056ea3c, SoftWallHitboxHeight);

asmFunc FloorHitboxHeight() {
    ASM(nofralloc;
        mr r4, r29;  // hitbox
        b HitboxHeight;)
}
kmCall(0x8056ec64, FloorHitboxHeight);

static float FallSpeedAlongUp(const Kart::Physics *physics) {
    const KartGravity *gravity = FindKartGravity(physics);
    if (gravity == nullptr || !gravity->isCustom)
        return physics->speed.y;
    return HeightAlong(physics->speed, gravity->up);
}
kmCall(0x80572eb0, FallSpeedAlongUp);
kmCall(0x80573030, FallSpeedAlongUp);

// fast fall uses only the vertical component of the hitbox offset
static void ImpulseRelPosAlongUp(const Kart::Physics *physics, const Kart::HitboxGroup *hitboxes, Vec3 *relPos) {
    const KartGravity *gravity = FindKartGravity(physics);
    if (gravity == nullptr || !gravity->isCustom)
        return;
    KeepOnlyPartAlongUp(*relPos, hitboxes->collisionData.relPos, gravity->up);
}

asmFunc ImpulseRelPos() {
    ASM(nofralloc;
        stfs f0, 0x68(r1);  // original instruction (relPos.x = 0, the second of the two stores)
        addi r5, r1, 0x68;  // relPos
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        mr r3, r31;  // Kart::Physics
        mr r4, r27;  // HitboxGroup
        bl ImpulseRelPosAlongUp;
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x805b745c, ImpulseRelPos);

// after applying the local impulse, clear it and disable the vertical correction in the caller
static int ApplyImpulseAlongUp(Kart::Physics *physics, const Kart::HitboxGroup *hitboxes, int applyY, Vec3 *impulse) {
    const KartGravity *gravity = FindKartGravity(physics);
    if (gravity == nullptr || !gravity->isCustom)
        return applyY;
    const Vec3 &up = gravity->up;
    Vec3 &speed0 = physics->speed0;
    Vec3 push = *impulse;
    if (applyY == 0)
        Flatten(push, up);
    else if ((hitboxes->collisionData.types & COLLISION_TYPE_FLOOR) != 0) {
        const float engineUpSpeed = HeightAlong(physics->engineSpeed, up);
        if (engineUpSpeed > 0.0f) {
            const float combinedUpSpeed = HeightAlong(speed0, up) + engineUpSpeed;
            if (combinedUpSpeed < 0.0f)
                SetHeight(speed0, up, combinedUpSpeed);
        }
    }
    const float upSpeedBefore = HeightAlong(speed0, up);
    Add(speed0, push);
    const float upSpeedAfter = HeightAlong(speed0, up);
    if (upSpeedBefore < 0.0f && upSpeedAfter > 0.0f && upSpeedAfter < SMALL_BOUNCE_SPEED)
        SetHeight(speed0, up, 0.0f);
    Set(*impulse, 0.0f, 0.0f, 0.0f);
    return 0;
}

asmFunc ApplyImpulse() {
    ASM(nofralloc;
        stw r0, 0x34(r1);  // original instruction (impulse.z)
        addi r6, r1, 0x2c;  // impulse
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        mr r3, r31;  // Kart::Physics
        mr r4, r27;  // HitboxGroup
        mr r5, r29;  // applyY
        bl ApplyImpulseAlongUp;
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        cmpwi r3, 0;  // the applyY test vanilla branches on next
        blr;)
}
kmCall(0x805b76c0, ApplyImpulse);

// before the start, karts retain only vertical speed at 0x38(r1)
static void PreRaceSpeedAlongUp(Kart::Link *kart, Vec3 *newSpeed0) {
    const KartGravity &gravity = GetKartGravity(*kart);
    if (!gravity.isCustom)
        return;
    KeepOnlyPartAlongUp(*newSpeed0, kart->GetPhysics().speed0, gravity.up);
}

asmFunc PreRaceSpeed() {
    ASM(nofralloc;
        stfs f0, 0x38(r1);  // original instruction
        addi r4, r1, 0x38;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        mr r3, r29;  // Kart::Sub
        bl PreRaceSpeedAlongUp;
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x80596b98, PreRaceSpeed);

static void DecayMovingWater(Kart::PhysicsHolder *holder, u32 onFloor, float floorRate, float airRate) {
    Kart::Physics *physics = holder->physics;
    const KartGravity *gravity = FindKartGravity(physics);
    if (gravity == nullptr || !gravity->isCustom) {
        holder->DecayMovingWaterVel(onFloor, floorRate, airRate);
        return;
    }
    const float fadeRate = onFloor != 0 ? floorRate : airRate;
    Vec3 &waterPush = holder->movingWaterVel;
    Scale(waterPush, fadeRate);
    Flatten(waterPush, gravity->up);
    physics->speed3 = waterPush;
}
kmCall(0x80598018, DecayMovingWater);

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar
