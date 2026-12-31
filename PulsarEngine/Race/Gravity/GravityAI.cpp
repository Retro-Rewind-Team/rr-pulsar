#include <kamek.hpp>
#include <core/nw4r/ut/Misc.hpp>
#include <MarioKartWii/Kart/KartManager.hpp>
#include <MarioKartWii/Kart/KartLink.hpp>
#include <MarioKartWii/Kart/KartMovement.hpp>
#include <MarioKartWii/AI/CPUDriving.hpp>
#include <MarioKartWii/AI/AIPlayer.hpp>
#include <MarioKartWii/AI/KartAIController.hpp>
#include <core/egg/Math/Math.hpp>
#include <Race/Gravity/Gravity.hpp>
#include <Race/Gravity/GravityMath.hpp>

namespace Pulsar {
namespace Race {
namespace Gravity {

using namespace GMath;

static inline Kart::Link *KartDrivenBy(const AI::Inputs *inputs) {
    return &inputs->controller;
}

static inline const KartGravity *CustomGravityOf(u32 playerIdx) {
    if (playerIdx >= MAX_PLAYERS)
        return nullptr;
    const KartGravity &gravity = GetKartGravity(static_cast<u8>(playerIdx));
    if (!gravity.isCustom)
        return nullptr;
    return &gravity;
}

static inline const KartGravity *CustomGravityOf(const Kart::Link *kart) {
    return CustomGravityOf(kart->GetPlayerIdx());
}

// positive offsets are to the right. only the sign is meaningful without normalization
static inline float DistanceRightOfLine(const Vec3 &along, const Vec3 &up, const Vec3 &offset, bool inRealUnits) {
    Vec3 rightOfLine;
    Cross(rightOfLine, along, up);
    if (inRealUnits)
        Normalize(rightOfLine);
    return Dot(rightOfLine, offset);
}

static inline void LeftOfLine(Vec3 &leftOfLine, const Vec3 &along, const Vec3 &up) {
    Cross(leftOfLine, up, along);
}

// sample gravity at the corner before the kart reaches it
static bool RoutePointUp(const AI::ENPTController *pathPoint, Vec3 &up) {
    if (CustomGravityOf(pathPoint->unknown_0x30) == nullptr)  // unknown_0x30 = the CPU's player index
        return false;
    const Vec3 pointPos = pathPoint->GetCurENPTPosition();
    float strength;
    if (!SampleGravityAt(pointPos, up, strength))
        return false;
    return !IsWorldUp(up);
}

// the signed corner angle determines drift direction
static void RouteCornerAngle(AI::ENPTController *pathPoint) {
    Vec3 up;
    if (!RoutePointUp(pathPoint, up)) {
        pathPoint->CalcCurveAngle();
        return;
    }
    const Vec3 previousPoint = pathPoint->GetPreENPTPosition();
    const Vec3 currentPoint = pathPoint->GetCurENPTPosition();
    const Vec3 nextPoint = pathPoint->GetNextENPTPosition();
    Vec3 incoming, outgoing, leftOfIncoming;
    Sub(incoming, currentPoint, previousPoint);
    Sub(outgoing, nextPoint, currentPoint);
    LeftOfLine(leftOfIncoming, incoming, up);
    Flatten(incoming, up);
    Flatten(outgoing, up);
    if (VANILLA_MIN_LENGTH_SQ < LengthSq(incoming))
        Normalize(incoming);
    Normalize(outgoing);
    float alignment = Dot(incoming, outgoing);
    if (1.0f < alignment)
        alignment = 1.0f;
    if (alignment < -1.0f)
        alignment = -1.0f;
    float angle = EGG::Math::Acos(alignment);
    if (0.0f < Dot(leftOfIncoming, outgoing))
        angle = -angle;
    pathPoint->someKindOfAngle = angle;
}
kmCall(0x8073c980, RouteCornerAngle);  // AIPathPoint::init
kmCall(0x8073d028, RouteCornerAngle);  // AIPathPoint::goNextPoint
kmCall(0x8073d1b8, RouteCornerAngle);  // FUN_8073d060
kmCall(0x8073d268, RouteCornerAngle);  // FUN_8073d248
kmCall(0x8073dfb4, RouteCornerAngle);  // AIPathPointBattle::init

// the route offset is the only use of unitTop during this call
static void RouteTargetWithSideOffset(float offsetRate, AI::ENPTController *pathPoint) {
    Vec3 up;
    if (!RoutePointUp(pathPoint, up)) {
        pathPoint->CalcNextPosition(offsetRate);
        return;
    }
    EGG::Vector3f &unitTop = EGG::Vector3f::unitTop;
    const EGG::Vector3f savedUnitTop = unitTop;
    unitTop = up;
    pathPoint->CalcNextPosition(offsetRate);
    unitTop = savedUnitTop;
}
kmCall(0x8073bd38, RouteTargetWithSideOffset);  // AIPathHandler::addOffsetRateAndRecalcTargetTrans
kmCall(0x8073c98c, RouteTargetWithSideOffset);  // AIPathPoint::init
kmCall(0x8073d034, RouteTargetWithSideOffset);  // AIPathPoint::goNextPoint
kmCall(0x8073d1c4, RouteTargetWithSideOffset);  // FUN_8073d060
kmCall(0x8073dfc0, RouteTargetWithSideOffset);  // AIPathPointBattle::init

static const float AVOID_STEER_NUDGE = 0.02f;
static const float AVOID_STEER_PER_UNIT = 4.0e-05f;

static float AvoidSide(const AI::AutoSteer *autoSteer, const Vec3 &cur, const Vec3 &next, const Vec3 &target) {
    const KartGravity *gravity = CustomGravityOf(KartDrivenBy(autoSteer->inputs));
    if (gravity == nullptr)
        return autoSteer->CalcAvoidSide(cur, next, target);
    Vec3 lineDirection, nextToTarget;
    Sub(lineDirection, next, cur);
    Sub(nextToTarget, target, next);
    return 0.0f <= DistanceRightOfLine(lineDirection, gravity->up, nextToTarget, false) ? AVOID_STEER_NUDGE : -AVOID_STEER_NUDGE;
}
kmCall(0x8072731c, AvoidSide);  // AIAutoSteer::stateInitAvoid
kmCall(0x80727468, AvoidSide);  // FUN_80727400

static float AvoidSideScaled(const AI::AutoSteer *autoSteer, const Vec3 &cur, const Vec3 &next, const Vec3 &target) {
    const KartGravity *gravity = CustomGravityOf(KartDrivenBy(autoSteer->inputs));
    if (gravity == nullptr)
        return autoSteer->CalcScaledAvoidSide(cur, next, target);
    Vec3 lineDirection, nextToTarget;
    Sub(lineDirection, next, cur);
    Sub(nextToTarget, target, next);
    const float distanceRight = DistanceRightOfLine(lineDirection, gravity->up, nextToTarget, true);
    const float distance = nw4r::ut::Abs(distanceRight);
    return 0.0f <= distanceRight ? distance * -AVOID_STEER_PER_UNIT : distance * AVOID_STEER_PER_UNIT;
}
kmCall(0x80727304, AvoidSideScaled);  // AIAutoSteer::stateInitAvoid

static float BlockLineSide(const AI::BlockLine *blockLine, const KartAIController &otherAI) {
    Kart::Link *kart = KartDrivenBy(blockLine->inputs);
    const KartGravity *gravity = CustomGravityOf(kart);
    if (gravity == nullptr)
        return blockLine->CalcSideOffset(otherAI);
    const Vec3 movingDirection = kart->GetMovement().vel1Dir;
    Vec3 toOtherKart;
    Sub(toOtherKart, otherAI.GetPosition(), kart->GetPosition());
    return DistanceRightOfLine(movingDirection, gravity->up, toOtherKart, true);
}
kmCall(0x80729bec, BlockLineSide);

static float HeightAboveProbe(const AI::ObjectSearcher *searcher, const Vec3 *objectPos, const Vec3 *probePos, float vanillaHeight) {
    const KartGravity *gravity = CustomGravityOf(searcher->playerId);
    if (gravity == nullptr)
        return vanillaHeight;
    Vec3 probeToObject;
    Sub(probeToObject, *objectPos, *probePos);
    return HeightAlong(probeToObject, gravity->up);
}

// preserve the object search threshold in f1
static asmFunc SearchObjectHeightThunk() {
    ASM(
        nofralloc;
        fsubs f2, f2, f0;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        stfd f1, 0x10(r1);
        mr r3, r27;  // AI::ObjectSearcher
        addi r4, r29, 0x30;  // &object->pos
        addi r5, r28, 0xc;  // &searchInfo->nextPos
        fmr f1, f2;
        bl HeightAboveProbe;
        fmr f2, f1;
        lfd f1, 0x10(r1);
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x8073a170, SearchObjectHeightThunk);

// preserve the item search thresholds in f0 and f1
static asmFunc SearchItemHeightThunk() {
    ASM(
        nofralloc;
        fsubs f2, f3, f2;
        stwu r1, -0x30(r1);
        mflr r0;
        stw r0, 0x34(r1);
        stfd f0, 0x10(r1);
        stfd f1, 0x18(r1);
        mr r3, r27;  // AI::ObjectSearcher
        addi r4, r25, 0x44;  // &item->pos
        addi r5, r28, 0xc;  // &searchInfo->nextPos
        fmr f1, f2;
        bl HeightAboveProbe;
        fmr f2, f1;
        lfd f0, 0x10(r1);
        lfd f1, 0x18(r1);
        lwz r0, 0x34(r1);
        mtlr r0;
        addi r1, r1, 0x30;
        blr;)
}
kmCall(0x8073a278, SearchItemHeightThunk);

// the recovery check reads the flattened y from both the stack and f0
static float FlattenStuckDistance(const AI::Stuck *stuck, Vec3 *delta) {
    const KartGravity *gravity = CustomGravityOf(KartDrivenBy(stuck->inputs));
    if (gravity == nullptr) {
        delta->y = 0.0f;
        return 0.0f;
    }
    Flatten(*delta, gravity->up);
    return delta->y;
}

// preserve cr0 across the replacement store at 0x3c(r1)
static asmFunc StuckFlattenThunk() {
    ASM(
        nofralloc;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        mfcr r0;
        stw r0, 0x10(r1);
        mr r3, r26;  // AI::Stuck
        addi r4, r1, 0x58;  // &delta, 0x38(r1) in the caller
        bl FlattenStuckDistance;
        fmr f0, f1;
        lwz r0, 0x10(r1);
        mtcrf 0xff, r0;
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x807453d8, StuckFlattenThunk);

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar
