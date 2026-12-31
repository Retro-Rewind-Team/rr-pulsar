#include <kamek.hpp>
#include <include/c_string.h>
#include <MarioKartWii/Kart/KartManager.hpp>
#include <MarioKartWii/Kart/KartLink.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>
#include <MarioKartWii/Item/PlayerObj.hpp>
#include <MarioKartWii/Item/ItemPlayer.hpp>
#include <MarioKartWii/Item/Obj/ItemObjVariants.hpp>
#include <MarioKartWii/Item/Obj/Banana.hpp>
#include <MarioKartWii/Item/Obj/KouraGreen.hpp>
#include <MarioKartWii/Item/Obj/KouraRed.hpp>
#include <MarioKartWii/Item/Obj/KouraTogezo.hpp>
#include <MarioKartWii/Kart/KartMovement.hpp>
#include <MarioKartWii/CourseMgr.hpp>
#include <Race/Gravity/Gravity.hpp>
#include <Race/Gravity/GravityMath.hpp>

namespace Pulsar {
namespace Race {
namespace Gravity {

using namespace GMath;

static const u32 COLLISION_INFO_VECTOR_COUNT = 6;

static void GetCollisionInfoVectors(CollisionInfo &info, Vec3 **vectors) {
    vectors[0] = &info.minDistInAllDir;
    vectors[1] = &info.maxDistInAllDir;
    vectors[2] = &info.dirToClosestTri;
    vectors[3] = &info.dirToClosestFloorTri;
    vectors[4] = &info.dirToClosestWallTri;
    vectors[5] = &info.unknown_0x3c;
}

// green and targeting shells store their three axes in different subclasses
static Vec3 *ShellDirections(Item::Obj *obj) {
    if (obj->itemObjId == OBJ_GREEN_SHELL)
        return static_cast<Item::ObjKouraGreen *>(obj)->unknown_0x1a4;
    return static_cast<Item::ObjTargeting *>(obj)->unknown_0x1a4;
}

static inline Vec3 &KartAxis(Item::PlayerObj *playerObj, u32 row) {
    return *reinterpret_cast<Vec3 *>(playerObj->transposeKartRotMtx.element[row]);
}
static const u32 KART_AXIS_LEFT = 0;
static const u32 KART_AXIS_UP = 1;
static const u32 KART_AXIS_FRONT = 2;

static bool HasCustomGravityAt(const Vec3 &pos, Vec3 &up, float &strength) {
    return SampleGravityAt(pos, up, strength) && (!IsWorldUp(up) || strength != 1.0f);
}

// nested calls reuse the outer item transform
struct ItemFlatSpace {
    FlatSpace flat;
    Vec3 pivot;
    bool isActive;
};
static ItemFlatSpace sItemSpace;

static inline void ItemPointToFlat(Vec3 &point) {
    sItemSpace.flat.PointToFlat(point, sItemSpace.pivot);
}
static inline void ItemPointToWorld(Vec3 &point) {
    sItemSpace.flat.PointToWorld(point, sItemSpace.pivot);
}

static void CollisionInfoToFlat(CollisionInfo *info) {
    Vec3 *vectors[COLLISION_INFO_VECTOR_COUNT];
    GetCollisionInfoVectors(*info, vectors);
    for (u32 i = 0; i < COLLISION_INFO_VECTOR_COUNT; ++i) sItemSpace.flat.ToFlat(*vectors[i]);
}

static void CollisionInfoToWorld(CollisionInfo *info) {
    Vec3 *vectors[COLLISION_INFO_VECTOR_COUNT];
    GetCollisionInfoVectors(*info, vectors);
    for (u32 i = 0; i < COLLISION_INFO_VECTOR_COUNT; ++i) sItemSpace.flat.ToWorld(*vectors[i]);
}

enum ItemValueKind {
    VALUE_DIRECTION,
    VALUE_POSITION,
    VALUE_ROTATION,
};

struct SavedItemValue {
    void *address;
    ItemValueKind kind;
    u8 worldBits[sizeof(Quat)];
    u8 flatBits[sizeof(Quat)];

    u32 Size() const {
        return kind == VALUE_ROTATION ? sizeof(Quat) : sizeof(Vec3);
    }
};

// restore unchanged values exactly to avoid accumulating rotation error
struct ItemFlatSpaceScope {
    static const u32 MAX_VALUES = 20;
    ItemFlatSpace previousSpace;
    SavedItemValue values[MAX_VALUES];
    u32 count;

    void Begin(const Vec3 &pivot, const Vec3 &up) {
        previousSpace = sItemSpace;
        sItemSpace.flat.Init(up);
        sItemSpace.pivot = pivot;
        sItemSpace.isActive = true;
        count = 0;
    }

    void AddValue(void *address, ItemValueKind kind) {
        if (count >= MAX_VALUES)
            return;
        SavedItemValue &value = values[count++];
        value.address = address;
        value.kind = kind;
        memcpy(value.worldBits, address, value.Size());
        if (kind == VALUE_DIRECTION)
            sItemSpace.flat.ToFlat(*static_cast<Vec3 *>(address));
        else if (kind == VALUE_POSITION)
            ItemPointToFlat(*static_cast<Vec3 *>(address));
        else
            sItemSpace.flat.BodyRotationToFlat(*static_cast<Quat *>(address));
        memcpy(value.flatBits, address, value.Size());
    }

    void AddDirection(Vec3 &direction) {
        AddValue(&direction, VALUE_DIRECTION);
    }
    void AddPosition(Vec3 &position) {
        AddValue(&position, VALUE_POSITION);
    }
    void AddRotation(Quat &rotation) {
        AddValue(&rotation, VALUE_ROTATION);
    }

    void End() {
        for (s32 index = static_cast<s32>(count) - 1; index >= 0; --index) {
            SavedItemValue &value = values[index];
            if (memcmp(value.address, value.flatBits, value.Size()) == 0) {
                memcpy(value.address, value.worldBits, value.Size());
            } else if (value.kind == VALUE_DIRECTION) {
                sItemSpace.flat.ToWorld(*static_cast<Vec3 *>(value.address));
            } else if (value.kind == VALUE_POSITION) {
                ItemPointToWorld(*static_cast<Vec3 *>(value.address));
            } else {
                sItemSpace.flat.BodyRotationToWorld(*static_cast<Quat *>(value.address));
            }
        }
        count = 0;
        sItemSpace = previousSpace;
    }
};

static void AddItemMovement(ItemFlatSpaceScope &scope, Item::Obj *obj) {
    scope.AddPosition(obj->position);
    scope.AddPosition(obj->lastPosition);
    scope.AddDirection(obj->speed);
    scope.AddDirection(obj->up);
    Vec3 *collisionVectors[COLLISION_INFO_VECTOR_COUNT];
    GetCollisionInfoVectors(obj->collision.info, collisionVectors);
    for (u32 i = 0; i < COLLISION_INFO_VECTOR_COUNT; ++i) scope.AddDirection(*collisionVectors[i]);
    scope.AddDirection(obj->unknown_0x150);  // bump direction
}

static void AddItemRotation(ItemFlatSpaceScope &scope, Item::Obj *obj) {
    scope.AddRotation(obj->quaternion);
    scope.AddDirection(obj->unknown_0x20[0]);
    scope.AddDirection(obj->unknown_0x20[1]);
    scope.AddDirection(obj->unknown_0x20[2]);
}

static void AddShellDirections(ItemFlatSpaceScope &scope, Item::Obj *obj) {
    Vec3 *directions = ShellDirections(obj);
    scope.AddDirection(directions[0]);
    scope.AddDirection(directions[1]);
    scope.AddDirection(directions[2]);
}

static void AddHomingTarget(ItemFlatSpaceScope &scope, Item::ObjKouraRed *obj) {
    scope.AddPosition(obj->unknown_0x288);  // lead point
    scope.AddDirection(obj->unknown_0x294);  // target's back
    scope.AddDirection(obj->unknown_0x2a0);  // homing velocity
}

static void AddHomingShell(ItemFlatSpaceScope &scope, Item::ObjKouraRed *obj) {
    AddItemMovement(scope, obj);
    AddShellDirections(scope, obj);
    AddHomingTarget(scope, obj);
}

struct ScaledGravityConstants {
    static const u32 MAX_CONSTANTS = 3;
    float *constants[MAX_CONSTANTS];
    float originalValues[MAX_CONSTANTS];
    u32 count;

    void Scale(float *first, float *second, float *third, float strength) {
        count = 0;
        if (strength == 1.0f)
            return;
        float *list[MAX_CONSTANTS] = {first, second, third};
        for (u32 i = 0; i < MAX_CONSTANTS; ++i) {
            if (list[i] == nullptr)
                continue;
            constants[count] = list[i];
            originalValues[count] = *list[i];
            *list[i] = originalValues[count] * strength;
            ++count;
        }
    }
    void Restore() {
        for (u32 i = 0; i < count; ++i) *constants[i] = originalValues[i];
        count = 0;
    }
};

static void ScaleShellGravity(ScaledGravityConstants &constants, float strength) {
    constants.Scale(&Item::shellStickGravity, &Item::shellRiseGravity, &Item::shellFallGravity, strength);
}

static bool CheckTrackCollision(bool skipTerrainInfo, CourseMgr *course, const Vec3 &pos, const Vec3 &prevPos, KCLBitfield mask, CollisionInfo *info, KCLTypeHolder *typeOut, u32 start, float radius) {
    if (skipTerrainInfo)
        return course->IsCollidingNoTerrainInfoNoTriangleCheck(pos, prevPos, mask, info, typeOut, start, radius);
    return course->IsCollidingNoTriangleCheck(pos, prevPos, mask, info, typeOut, start, radius);
}

static bool CheckTrackCollisionFromFlat(
  bool skipTerrainInfo, CourseMgr *course, const Vec3 *pos, const Vec3 *prevPos, KCLBitfield mask, CollisionInfo *info, KCLTypeHolder *typeOut, u32 start, float radius) {
    if (!sItemSpace.isActive)
        return CheckTrackCollision(skipTerrainInfo, course, *pos, *prevPos, mask, info, typeOut, start, radius);
    Vec3 worldPos = *pos;
    ItemPointToWorld(worldPos);
    Vec3 worldPrevPos = *prevPos;
    ItemPointToWorld(worldPrevPos);
    if (info != nullptr)
        CollisionInfoToWorld(info);
    const bool collided = CheckTrackCollision(skipTerrainInfo, course, worldPos, worldPrevPos, mask, info, typeOut, start, radius);
    if (info != nullptr)
        CollisionInfoToFlat(info);
    return collided;
}

static bool TrackCollisionProxy(CourseMgr *course, const Vec3 *pos, const Vec3 *prevPos, KCLBitfield mask, CollisionInfo *info, KCLTypeHolder *typeOut, u32 start, float radius) {
    return CheckTrackCollisionFromFlat(false, course, pos, prevPos, mask, info, typeOut, start, radius);
}
kmCall(0x807b760c, TrackCollisionProxy);  // ThrowableMove
kmCall(0x807b5580, TrackCollisionProxy);  // ShellGroundMove
kmCall(0x807b56ac, TrackCollisionProxy);  // ShellGroundMove, steep floors
kmCall(0x807a73f8, TrackCollisionProxy);  // FreeFallMove
kmCall(0x807b4ef8, TrackCollisionProxy);  // shell spline
kmCall(0x807b36d8, TrackCollisionProxy);  // red shell homing

static bool TrackCollisionNoTerrainProxy(CourseMgr *course, const Vec3 *pos, const Vec3 *prevPos, KCLBitfield mask, CollisionInfo *info, KCLTypeHolder *typeOut, u32 start, float radius) {
    return CheckTrackCollisionFromFlat(true, course, pos, prevPos, mask, info, typeOut, start, radius);
}
kmCall(0x807a2414, TrackCollisionNoTerrainProxy);  // landing check

// callers can hold several returned pointers at once
static const u32 PROXY_RESULT_COUNT = 4;  // has to be a power of 2
static Vec3 sProxyResults[PROXY_RESULT_COUNT];
static u32 sNextProxyResult = 0;

static Vec3 &NextProxyResult() {
    Vec3 &result = sProxyResults[sNextProxyResult & (PROXY_RESULT_COUNT - 1)];
    ++sNextProxyResult;
    return result;
}

static const Vec3 *KartPositionProxy(const Kart::Link *link) {
    const Vec3 *position = &link->GetPosition();
    if (!sItemSpace.isActive)
        return position;
    Vec3 &result = NextProxyResult();
    result = *position;
    ItemPointToFlat(result);
    return &result;
}
kmCall(0x807b3024, KartPositionProxy);  // homing, target
kmCall(0x807b31bc, KartPositionProxy);
kmCall(0x807b327c, KartPositionProxy);
kmCall(0x807b3518, KartPositionProxy);  // homing, owner
kmCall(0x807ab2f0, KartPositionProxy);  // remote homing, target
kmCall(0x807acbac, KartPositionProxy);  // blue altitude, owner
kmCall(0x807acbe8, KartPositionProxy);  // blue altitude, target
kmCall(0x807b7374, KartPositionProxy);  // throw launch
kmCall(0x807b525c, KartPositionProxy);  // shell launch

static const Vec3 *DirectionToFlat(const Vec3 *direction) {
    if (!sItemSpace.isActive)
        return direction;
    Vec3 &result = NextProxyResult();
    result = *direction;
    sItemSpace.flat.ToFlat(result);
    return &result;
}

static const Vec3 *KartForwardProxy(const Kart::Link *link) {
    return DirectionToFlat(&link->GetBodyMatCol2());
}
kmCall(0x807b2fa8, KartForwardProxy);  // homing, leading the target

static const Vec3 *KartSpeedProxy(const Kart::Link *link) {
    return DirectionToFlat(&link->GetSpeed());
}
kmCall(0x807b34b4, KartSpeedProxy);  // homing, matching the target's speed

// sticky road launches read only smoothedUp from this movement object
static u32 sFakeMovement[0x50 / 4];
static Kart::Movement *KartMovementProxy(Kart::Link *link) {
    Kart::Movement *movement = &link->GetMovement();
    if (!sItemSpace.isActive)
        return movement;
    Vec3 up = movement->smoothedUp;
    sItemSpace.flat.ToFlat(up);
    Kart::Movement *fake = reinterpret_cast<Kart::Movement *>(sFakeMovement);
    fake->smoothedUp = up;
    return fake;
}
kmCall(0x80794db4, KartMovementProxy);

static void RoutePointHighProxy(const Vec3 *route, Vec3 &out) {
    Item::CalcRoutePointHigh(route, out);
    if (sItemSpace.isActive)
        ItemPointToFlat(out);
}
kmCall(0x807b4e00, RoutePointHighProxy);

static void RoutePointProxy(const Vec3 *route, Vec3 &out) {
    Item::CalcRoutePoint(route, out);
    if (sItemSpace.isActive)
        ItemPointToFlat(out);
}
kmCall(0x807b4e28, RoutePointProxy);

static void ThrowableMove(Item::ObjThrowable *obj, float gravity, float drag, float bounce) {
    Vec3 up;
    float strength;
    if (sItemSpace.isActive || !HasCustomGravityAt(obj->position, up, strength)) {
        obj->UpdateThrownMovement(gravity, drag, bounce);
        return;
    }
    ItemFlatSpaceScope scope;
    scope.Begin(obj->position, up);
    AddItemMovement(scope, obj);
    obj->UpdateThrownMovement(gravity * strength, drag, bounce);
    scope.End();
}
kmCall(0x807a3ec0, ThrowableMove);  // banana
kmCall(0x807a3ed4, ThrowableMove);
kmCall(0x807a4b88, ThrowableMove);  // bob-omb
kmCall(0x807a4b9c, ThrowableMove);
kmCall(0x807a7a14, ThrowableMove);  // fake item box
kmCall(0x807a7a28, ThrowableMove);

static void FreeFallMove(Item::Obj *obj) {
    Vec3 up;
    float strength;
    if (sItemSpace.isActive || !HasCustomGravityAt(obj->position, up, strength)) {
        obj->UpdateFreeFall();
        return;
    }
    ScaledGravityConstants gravityConstants;
    gravityConstants.Scale(&Item::freeFallGravity, nullptr, nullptr, strength);
    ItemFlatSpaceScope scope;
    scope.Begin(obj->position, up);
    AddItemMovement(scope, obj);
    AddItemRotation(scope, obj);
    scope.AddPosition(obj->unknown_0x144);  // anchor point
    obj->UpdateFreeFall();
    scope.End();
    gravityConstants.Restore();
}
kmBranch(0x807a38ec, FreeFallMove);  // only ever called through this thunk

// cancel the fixed y impulse before applying it along local gravity
static const float BANANA_SPIN_OUT_DROP = 2.5f;

static void BananaSpinOut(Item::ObjBanana *obj) {
    Vec3 up;
    float strength;
    if (HasCustomGravityAt(obj->position, up, strength)) {
        Vec3 &speed = obj->speed;
        speed.y += BANANA_SPIN_OUT_DROP;
        AddScaled(speed, up, -BANANA_SPIN_OUT_DROP * strength);
    }
    obj->UpdateSpinOut();
}
kmCall(0x807a3ea4, BananaSpinOut);

static void ShellGroundMove(Item::ObjMiddle *obj, float speed) {
    Vec3 up;
    float strength;
    if (sItemSpace.isActive || !HasCustomGravityAt(obj->position, up, strength)) {
        obj->UpdateShellGroundMovement(speed);
        return;
    }
    ScaledGravityConstants gravityConstants;
    ScaleShellGravity(gravityConstants, strength);
    ItemFlatSpaceScope scope;
    scope.Begin(obj->position, up);
    AddItemMovement(scope, obj);
    AddShellDirections(scope, obj);
    obj->UpdateShellGroundMovement(speed);
    scope.End();
    gravityConstants.Restore();
}
kmCall(0x807aad94, ShellGroundMove);  // red
kmCall(0x807ad5c0, ShellGroundMove);  // blue
kmCall(0x807aecd0, ShellGroundMove);  // green
kmCall(0x807b4b14, ShellGroundMove);  // route steering
kmBranch(0x807aab90, ShellGroundMove);  // tail calls
kmBranch(0x807ab384, ShellGroundMove);

static void ShellSteer(Item::ObjMiddle *obj, const Vec3 &direction) {
    Vec3 up;
    float strength;
    if (sItemSpace.isActive || !HasCustomGravityAt(obj->position, up, strength)) {
        obj->SteerShell(direction);
        return;
    }
    ItemFlatSpaceScope scope;
    scope.Begin(obj->position, up);
    Vec3 flatDirection = direction;
    sItemSpace.flat.ToFlat(flatDirection);
    scope.AddDirection(obj->speed);
    scope.AddDirection(obj->up);
    AddShellDirections(scope, obj);
    obj->SteerShell(flatDirection);
    scope.End();
}
kmCall(0x807b4d08, ShellSteer);

// keep this scope off the stack because nested route hooks already allocate two more
static ItemFlatSpaceScope sSplineScope;
static ScaledGravityConstants sSplineGravityConstants;

static s32 EnterSplineFlatSpace(Item::ObjTargeting *obj) {
    Vec3 up;
    float strength;
    if (sItemSpace.isActive || !HasCustomGravityAt(obj->position, up, strength))
        return 0;
    ScaleShellGravity(sSplineGravityConstants, strength);
    sSplineScope.Begin(obj->position, up);
    AddItemMovement(sSplineScope, obj);
    AddShellDirections(sSplineScope, obj);
    return 1;
}

static void LeaveSplineFlatSpace() {
    sSplineScope.End();
    sSplineGravityConstants.Restore();
}

static void ShellSplineMove(Item::ObjTargeting *obj, u32 unk0, u32 unk1, float unk2, float unk3) {
    const s32 inFlatSpace = EnterSplineFlatSpace(obj);
    obj->UpdateRouteMovement(unk0, unk1, unk2, unk3);
    if (inFlatSpace != 0)
        LeaveSplineFlatSpace();
}
kmCall(0x807b50dc, ShellSplineMove);

static u32 ShellHoming(Item::ObjKouraRed *obj, s32 unk0, float speed, float rate) {
    Vec3 up;
    float strength;
    if (sItemSpace.isActive || !HasCustomGravityAt(obj->position, up, strength))
        return obj->UpdateHoming(unk0, speed, rate);
    ScaledGravityConstants gravityConstants;
    ScaleShellGravity(gravityConstants, strength);
    ItemFlatSpaceScope scope;
    scope.Begin(obj->position, up);
    AddHomingShell(scope, obj);
    const u32 result = obj->UpdateHoming(unk0, speed, rate);
    scope.End();
    gravityConstants.Restore();
    return result;
}
kmCall(0x807ab0b0, ShellHoming);
kmCall(0x807ab0c8, ShellHoming);
kmCall(0x807ab0e8, ShellHoming);
kmCall(0x807ab2bc, ShellHoming);  // from RemoteHoming, which is already in flat space

// remote homing checks the distance to the target in the xz plane
static void RemoteHoming(Item::ObjKouraRed *obj) {
    Vec3 up;
    float strength;
    if (sItemSpace.isActive || !HasCustomGravityAt(obj->position, up, strength)) {
        obj->UpdateRemoteHoming();
        return;
    }
    ScaledGravityConstants gravityConstants;
    ScaleShellGravity(gravityConstants, strength);
    ItemFlatSpaceScope scope;
    scope.Begin(obj->position, up);
    AddHomingShell(scope, obj);
    obj->UpdateRemoteHoming();
    scope.End();
    gravityConstants.Restore();
}
kmWritePointer(0x808d21ec, RemoteHoming);  // its slot in the red shell's state table

// the model update skips rotations when up.y drops below -0.98
static void ShellModelRotation(Item::ObjMiddle *obj) {
    Vec3 up;
    float strength;
    if (sItemSpace.isActive || !HasCustomGravityAt(obj->position, up, strength)) {
        obj->UpdateShellRotation();
        return;
    }
    ItemFlatSpaceScope scope;
    scope.Begin(obj->position, up);
    scope.AddRotation(obj->quaternion);
    scope.AddDirection(obj->up);
    obj->UpdateShellRotation();
    scope.End();
}
kmCall(0x807aecd8, ShellModelRotation);  // green
kmCall(0x807aa978, ShellModelRotation);  // red

static float GroundDistanceSqToTarget(const Item::Obj &obj, const Vec3 &toTarget) {
    Vec3 up;
    float strength;
    if (!HasCustomGravityAt(obj.position, up, strength))
        return toTarget.x * toTarget.x + toTarget.z * toTarget.z;

    Vec3 alongGround = toTarget;
    Flatten(alongGround, up);
    return LengthSq(alongGround);
}

// r4 points to the completed target vector and is used again after the distance check
static asmFunc TargetDistanceThunk() {
    ASM(
        nofralloc;
        mr r3, r27;
        bl GroundDistanceSqToTarget;
        fmr f31, f1;
        lfs f0, 0x44(r31);
        addi r4, r1, 0x8;
        blr;)
}
kmBranch(0x807b3998, TargetDistanceThunk);
kmPatchExitPoint(TargetDistanceThunk, 0x807b39a8);

static const float BLUE_SHELL_MIN_HEIGHT_ABOVE_OWNER = 300.0f;

static void KeepBlueShellAboveOwner(Item::Obj *obj, const Vec3 *ownerPos) {
    Vec3 &pos = obj->position;
    Vec3 up;
    float strength;
    if (!HasCustomGravityAt(pos, up, strength)) {
        const float minY = ownerPos->y + BLUE_SHELL_MIN_HEIGHT_ABOVE_OWNER;
        if (!(pos.y >= minY))
            pos.y = minY;
        return;
    }
    Vec3 fromOwner;
    Sub(fromOwner, pos, *ownerPos);
    const float heightAboveOwner = HeightAlong(fromOwner, up);
    if (heightAboveOwner < BLUE_SHELL_MIN_HEIGHT_ABOVE_OWNER)
        AddScaled(pos, up, BLUE_SHELL_MIN_HEIGHT_ABOVE_OWNER - heightAboveOwner);
}

// r3 holds the owner position and r30 holds the shell
static asmFunc KeepBlueShellAboveOwnerThunk() {
    ASM(
        nofralloc;
        mr r4, r3;
        mr r3, r30;
        bl KeepBlueShellAboveOwner;
        blr;)
}
kmBranch(0x807b4b44, KeepBlueShellAboveOwnerThunk);
kmPatchExitPoint(KeepBlueShellAboveOwnerThunk, 0x807b4b60);

static void BlueShellCollisionPush(Item::Obj *obj) {
    Vec3 &pos = obj->position;
    const Vec3 &pushOut = obj->collision.info.dirToClosestTri;
    Vec3 up;
    float strength;
    if (!HasCustomGravityAt(pos, up, strength)) {
        pos.y = pos.y + pushOut.y;
        return;
    }
    AddScaled(pos, up, HeightAlong(pushOut, up));
}

static asmFunc BlueShellCollisionPushThunk() {
    ASM(
        nofralloc;
        mr r3, r31;
        bl BlueShellCollisionPush;
        blr;)
}
kmBranch(0x807b4394, BlueShellCollisionPushThunk);
kmPatchExitPoint(BlueShellCollisionPushThunk, 0x807b43a4);

static void BlueShellAltitude(Item::ObjKouraTogezo *obj, s32 update) {
    Vec3 up;
    float strength;
    if (sItemSpace.isActive || !HasCustomGravityAt(obj->position, up, strength)) {
        obj->UpdateAltitude(update);
        return;
    }
    ItemFlatSpaceScope scope;
    scope.Begin(obj->position, up);
    scope.AddPosition(obj->position);
    scope.AddDirection(obj->speed);
    scope.AddPosition(obj->initialPosition);
    obj->UpdateAltitude(update);
    scope.End();
}
kmCall(0x807ad628, BlueShellAltitude);
kmCall(0x807ad8d8, BlueShellAltitude);
kmCall(0x807ada74, BlueShellAltitude);

static void BlueShellModelBasis(Item::ObjKouraTogezo *obj, const Vec3 &direction, s32 smooth) {
    Vec3 up;
    float strength;
    if (sItemSpace.isActive || !HasCustomGravityAt(obj->position, up, strength)) {
        obj->UpdateModelBasis(direction, smooth);
        return;
    }
    ItemFlatSpaceScope scope;
    scope.Begin(obj->position, up);
    Vec3 flatDirection = direction;
    sItemSpace.flat.ToFlat(flatDirection);
    scope.AddDirection(obj->unknown_0x20[0]);
    scope.AddDirection(obj->unknown_0x20[1]);
    scope.AddDirection(obj->unknown_0x20[2]);
    scope.AddDirection(obj->unknown_0x30c);
    scope.AddDirection(obj->unknown_0x318);
    obj->UpdateModelBasis(flatDirection, smooth);
    scope.End();
}
kmCall(0x807ad638, BlueShellModelBasis);
kmCall(0x807ad8e8, BlueShellModelBasis);
kmCall(0x807adb1c, BlueShellModelBasis);
kmCall(0x807ade80, BlueShellModelBasis);

// launches follow the kart even when the item spawns outside its field
static bool BeginFlatSpaceAroundKart(ItemFlatSpaceScope &scope, Item::PlayerObj *playerObj, Item::Obj *obj, bool isShell) {
    if (sItemSpace.isActive || !TrackHasFields())
        return false;
    const KartGravity &gravity = GetKartGravity(*playerObj);
    if (!gravity.isCustom)
        return false;
    scope.Begin(playerObj->playerPos, gravity.up);
    scope.AddDirection(KartAxis(playerObj, KART_AXIS_LEFT));
    scope.AddDirection(KartAxis(playerObj, KART_AXIS_UP));
    scope.AddDirection(KartAxis(playerObj, KART_AXIS_FRONT));
    scope.AddPosition(playerObj->playerPos);
    scope.AddDirection(playerObj->playerSpeed);
    scope.AddDirection(playerObj->posDifference);
    scope.AddPosition(obj->position);
    scope.AddDirection(obj->speed);
    scope.AddRotation(obj->quaternion);
    if (isShell)
        AddShellDirections(scope, obj);
    return true;
}

static void ThrowLaunch(Item::ObjThrowable *obj, Item::PlayerObj *playerObj, u32 delay, bool isThrow, float speed, float throwHeight, float dropHeight) {
    ItemFlatSpaceScope scope;
    const bool active = BeginFlatSpaceAroundKart(scope, playerObj, obj, false);
    obj->SetInitialPositionImpl(*playerObj, delay, isThrow, speed, throwHeight, dropHeight);
    if (active)
        scope.End();
}
kmCall(0x807a3c30, ThrowLaunch);  // banana
kmCall(0x807a3c60, ThrowLaunch);
kmCall(0x807a4ac4, ThrowLaunch);  // bob-omb
kmCall(0x807a4af8, ThrowLaunch);
kmCall(0x807a4b18, ThrowLaunch);
kmCall(0x807a7990, ThrowLaunch);  // fake item box
kmCall(0x807a79c0, ThrowLaunch);

static void ShellLaunch(Item::ObjMiddle *obj, Item::PlayerObj *playerObj, s32 bounces, s32 isForward, u32 flying, float speed) {
    ItemFlatSpaceScope scope;
    const bool active = BeginFlatSpaceAroundKart(scope, playerObj, obj, true);
    obj->SetShellInitialPosition(*playerObj, bounces, isForward, flying, speed);
    if (active)
        scope.End();
}
kmCall(0x807aa6e4, ShellLaunch);  // red
kmCall(0x807aa7f0, ShellLaunch);
kmCall(0x807ac744, ShellLaunch);  // blue
kmCall(0x807aebe4, ShellLaunch);  // green
kmCall(0x807aec30, ShellLaunch);
kmCall(0x807b48ac, ShellLaunch);  // red/blue targeting init

static const KartGravity *GetItemPlayerGravity(const Item::Player *itemPlayer) {
    if (!TrackHasFields())
        return nullptr;
    const u8 playerIdx = itemPlayer->id;
    if (playerIdx >= MAX_PLAYERS)
        return nullptr;
    const KartGravity &gravity = GetKartGravity(playerIdx);
    if (!gravity.isCustom)
        return nullptr;
    return &gravity;
}

static void MoveDirectionUpwardsForThrow(const Item::Player *itemPlayer, Vec3 *moveDirection) {
    const KartGravity *gravity = GetItemPlayerGravity(itemPlayer);
    if (gravity == nullptr)
        return;
    moveDirection->y = HeightAlong(*moveDirection, gravity->up);  // only .y gets read after this
}

static float FrontUpwardsForThrow(const Item::Player *itemPlayer, const Vec3 *kartFront) {
    const KartGravity *gravity = GetItemPlayerGravity(itemPlayer);
    if (gravity == nullptr)
        return kartFront->y;
    return HeightAlong(*kartFront, gravity->up);
}

// r29 holds the player and the normalized movement direction is at 0x14(r1)
static asmFunc MoveDirectionUpwardsThunk() {
    ASM(
        nofralloc;
        mr r3, r29;
        addi r4, r1, 0x14;
        bl MoveDirectionUpwardsForThrow;
        lwz r3, 0x0(r29);  // replaced instruction
        blr;)
}
kmBranch(0x80797aac, MoveDirectionUpwardsThunk);
kmPatchExitPoint(MoveDirectionUpwardsThunk, 0x80797ab0);

// r3 points to the front axis
static asmFunc FrontUpwardsThunk() {
    ASM(
        nofralloc;
        mr r4, r3;
        mr r3, r29;
        bl FrontUpwardsForThrow;
        fmr f31, f1;
        blr;)
}
kmBranch(0x80797b0c, FrontUpwardsThunk);
kmPatchExitPoint(FrontUpwardsThunk, 0x80797b10);

// the game reverses the launch direction for items dropped behind the kart
static const u32 ITEMS_THAT_FACE_FORWARD = (1u << OBJ_GREEN_SHELL) | (1u << OBJ_RED_SHELL) | (1u << OBJ_BLUE_SHELL);

static void SpawnRotation(Quat *rotation, Vec3 *axes) {
    Item::Obj *obj = reinterpret_cast<Item::Obj *>(reinterpret_cast<u8 *>(rotation) - offsetof(Item::Obj, quaternion));
    const u8 ownerIdx = obj->playerUsedItemId;
    const Item::Manager *itemManager = Item::Manager::sInstance;
    if (!TrackHasFields() || ownerIdx >= MAX_PLAYERS || itemManager == nullptr || ownerIdx >= itemManager->playerCount || !GetKartGravity(ownerIdx).isCustom) {
        Item::GetQuatFromMat(rotation, axes);
        return;
    }
    const Vec3 &up = GetKartGravity(ownerIdx).up;
    Item::PlayerObj *playerObj = &itemManager->players[ownerIdx].playerObj;
    Vec3 front = KartAxis(playerObj, KART_AXIS_FRONT);
    const u32 itemObjId = static_cast<u32>(obj->itemObjId);
    if (((1u << itemObjId) & ITEMS_THAT_FACE_FORWARD) == 0)
        Set(front, -front.x, -front.y, -front.z);
    Flatten(front, up);
    if (!Normalize(front))
        AnyPerpendicular(front, up);
    Vec3 &rightAxis = axes[0];
    Vec3 &upAxis = axes[1];
    Vec3 &frontAxis = axes[2];
    upAxis = up;
    frontAxis = front;
    Cross(rightAxis, upAxis, frontAxis);
    Normalize(rightAxis);
    obj->up = up;
    Item::GetQuatFromMat(rotation, axes);
}
kmCall(0x8079e0e4, SpawnRotation);

// return 2 after easing to skip the default up.y < 0.98 check
static const float UP_EASING_UPRIGHT = 0.98f;
static const float UP_EASING_KEEP = 0.95f;
static const float UP_EASING_STEP = 0.05f;
static const u32 ITEM_FLAG74_NO_UP_EASING = 0x80;
static const float VANILLA_SKIPS_UP_EASING = 2.0f;

static float EaseItemUpTowardsGravity(Item::Obj *obj) {
    Vec3 &up = obj->up;
    Vec3 gravityUp;
    float strength;
    if (!HasCustomGravityAt(obj->position, gravityUp, strength))
        return up.y;
    if ((obj->bitfield74 & ITEM_FLAG74_NO_UP_EASING) == 0 && Dot(up, gravityUp) < UP_EASING_UPRIGHT) {
        Vec3 eased(up.x * UP_EASING_KEEP + gravityUp.x * UP_EASING_STEP, up.y * UP_EASING_KEEP + gravityUp.y * UP_EASING_STEP, up.z * UP_EASING_KEEP + gravityUp.z * UP_EASING_STEP);
        if (Normalize(eased))
            up = eased;
    }
    return VANILLA_SKIPS_UP_EASING;
}

static asmFunc EaseItemUpThunk() {
    ASM(
        nofralloc;
        mr r3, r29;  // the item
        bl EaseItemUpTowardsGravity;
        blr;)
}
kmBranch(0x8079f78c, EaseItemUpThunk);
kmPatchExitPoint(EaseItemUpThunk, 0x8079f790);

// fields can extend below the item deletion plane
static void DeleteItemBelowZero(Item::Obj *obj, bool sendEvent) {
    if (TrackHasFields()) {
        Vec3 up;
        float strength;
        if (SampleGravityAt(obj->position, up, strength))
            return;
    }
    obj->DisappearDueToExcess(sendEvent);
}
kmCall(0x8079f76c, DeleteItemBelowZero);

// bounce clamps vertical speed and reverses horizontal speed in separate instructions
static bool sObjectBounceInFlatSpace = false;
static FlatSpace sObjectBounceFlat;

static void ObjectBounceSpeedToFlat(Item::Obj *obj) {
    sObjectBounceInFlatSpace = false;
    Vec3 up;
    float strength;
    if (!HasCustomGravityAt(obj->position, up, strength))
        return;
    sObjectBounceFlat.Init(up);
    sObjectBounceFlat.ToFlat(obj->speed);
    sObjectBounceInFlatSpace = true;
}

// r26 holds the item
static asmFunc ObjectBounceThunk() {
    ASM(
        nofralloc;
        mr r3, r26;
        bl ObjectBounceSpeedToFlat;
        lfs f2, 0x54(r26);
        blr;)
}
kmBranch(0x807a2148, ObjectBounceThunk);
kmPatchExitPoint(ObjectBounceThunk, 0x807a214c);

static void ObjectBounceSpeedToWorld(Vec3 *out, Vec3 *speed) {
    if (sObjectBounceInFlatSpace) {
        sObjectBounceFlat.ToWorld(*speed);
        sObjectBounceInFlatSpace = false;
    }
    *out = -*speed;
}
kmCall(0x807a217c, ObjectBounceSpeedToWorld);

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar
