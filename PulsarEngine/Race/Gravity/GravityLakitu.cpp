#include <kamek.hpp>
#include <MarioKartWii/Kart/KartPlayer.hpp>
#include <MarioKartWii/Kart/KartPhysics.hpp>
#include <MarioKartWii/Lakitu/LakituPlayer.hpp>
#include <Race/Gravity/Gravity.hpp>
#include <Race/Gravity/GravityMath.hpp>

namespace Pulsar {
namespace Race {
namespace Gravity {

using namespace GMath;

// both the position and model basis reuse this up vector
static void LakituRight(Vec3 *right, Vec3 *up, const Vec3 *forward, const Kart::Link *kart) {
    const KartGravity &gravity = GetKartGravity(*kart);
    if (gravity.isCustom)
        *up = gravity.up;
    *right = Vec3::Cross(*up, *forward);
    if (gravity.isCustom && LengthSq(*right) <= VANILLA_MIN_LENGTH_SQ)
        AnyPerpendicular(*right, *up);
}

static asmFunc LakituOffsetHook() {
    ASM(
        nofralloc;
        lwz r6, 0x1cc(r29);
        b LakituRight;)
}
kmCall(0x807231b4, LakituOffsetHook);

static asmFunc LakituRotationHook() {
    ASM(
        nofralloc;
        lwz r6, 0(r29);
        b LakituRight;)
}
kmCall(0x807200f0, LakituRotationHook);

static double FaceKart(Vec3 *direction, const Lakitu::Movement *move) {
    const KartGravity &gravity = GetKartGravity(move->kartPlayer);
    if (gravity.isCustom) {
        Sub(*direction, move->kartPlayer.GetPosition(), move->position);
        Flatten(*direction, gravity.up);
    }
    return direction->NormalizeAndGetNorm();
}

static asmFunc FaceKartHook() {
    ASM(
        nofralloc;
        mr r4, r28;
        b FaceKart;)
}
kmCall(0x8071f13c, FaceKartHook);

static void FaceBackwards(Vec3 *direction, const Lakitu::Movement *move) {
    const KartGravity &gravity = GetKartGravity(move->kartPlayer);
    if (gravity.isCustom) {
        QuatRotate(*direction, move->kartPlayer.GetPhysics().mainRot, WorldForward());
        Scale(*direction, -1.0f);
        Flatten(*direction, gravity.up);
    }
    direction->Normalize();
}

static asmFunc FaceBackwardsHook() {
    ASM(
        nofralloc;
        mr r4, r29;
        b FaceBackwards;)
}
kmCall(0x8071f278, FaceBackwardsHook);

// the forward offset already follows the kart
static void RedirectLift(Lakitu::Movement *move, Vec3 *position) {
    const KartGravity &gravity = GetKartGravity(move->kartPlayer);
    if (gravity.isCustom) {
        position->y -= 100.0f;
        AddScaled(*position, gravity.up, 100.0f);
    }
}

static void StartLift(Lakitu::Movement *move, Vec3 *position, bool snap) {
    RedirectLift(move, position);
    move->SetPosition(*position, snap);
}
kmCall(0x807243f0, StartLift);

static void UpdateLift(Lakitu::Movement *move, Vec3 *position) {
    RedirectLift(move, position);
    move->SetBasePosition(*position);
}
kmCall(0x807245f4, UpdateLift);

static void EndLift(Lakitu::Movement *move, Vec3 *position) {
    const KartGravity &gravity = GetKartGravity(move->kartPlayer);
    if (gravity.isCustom) {
        FlatSpace flat;
        flat.Init(gravity.up);
        flat.PointToWorld(*position, move->basePosition);
    }
    move->SetBasePosition(*position);
}
kmCall(0x807246b0, EndLift);

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar
