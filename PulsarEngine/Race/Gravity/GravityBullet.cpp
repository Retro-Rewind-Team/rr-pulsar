#include <kamek.hpp>
#include <MarioKartWii/Kart/KartKiller.hpp>
#include <MarioKartWii/Kart/KartMovement.hpp>
#include <MarioKartWii/Kart/KartPhysics.hpp>
#include <Race/Gravity/Gravity.hpp>
#include <Race/Gravity/GravityMath.hpp>

namespace Pulsar {
namespace Race {
namespace Gravity {

using namespace GMath;

// steering uses xz distance, so apply the hover offset after rotating the route point
static void FlattenBulletPoint(Vec3 &point, const Kart::Killer &bill, bool elevated) {
    const KartGravity &gravity = GetKartGravity(bill);
    if (gravity.isCustom) {
        FlatSpace flat;
        flat.Init(gravity.up);
        flat.PointToFlat(point, bill.GetPosition());
    }
    if (elevated)
        point.y += 100.0f;
}

static Vec3 BulletCurPoint(const Kart::Killer &bill, bool elevated, float *deviation) {
    Vec3 point = bill.GetCurITPTPosition(false, deviation);
    FlattenBulletPoint(point, bill, elevated);
    return point;
}
kmCall(0x8059c2d0, BulletCurPoint);

static Vec3 BulletNextPoint(const Kart::Killer &bill, bool elevated, float *deviation) {
    Vec3 point = bill.GetNextITPTPosition(false, deviation);
    FlattenBulletPoint(point, bill, elevated);
    return point;
}
kmCall(0x8059c2e4, BulletNextPoint);
kmCall(0x8059c488, BulletNextPoint);
kmCall(0x8059d12c, BulletNextPoint);
kmCall(0x8059d6c0, BulletNextPoint);

// use the route tangent when the point has no floor hit
static Vec3 BulletRouteCross(const Vec3 &tangent, const Vec3 &worldUp, const Vec3 &point) {
    Vec3 up;
    float strength;
    if (SampleGravityAt(point, up, strength))
        return Vec3::Cross(tangent, up);
    return Vec3::Cross(tangent, worldUp);
}

static asmFunc BulletRouteCrossHook() {
    ASM(
        nofralloc;
        mr r6, r28;
        b BulletRouteCross;)
}
kmCall(0x8059da98, BulletRouteCrossHook);

static void BulletSteer(Kart::Killer &bill) {
    const KartGravity &gravity = GetKartGravity(bill);
    if (!gravity.isCustom) {
        bill.Steer();
        return;
    }
    FlatSpace flat;
    flat.Init(gravity.up);
    Quat &rotation = bill.GetPhysics().mainRot;
    flat.BodyRotationToFlat(rotation);
    bill.Steer();
    flat.BodyRotationToWorld(rotation);
}
kmCall(0x8059bd74, BulletSteer);

static int BulletUp(Kart::Killer &bill) {
    const KartGravity &gravity = GetKartGravity(bill);
    if (!gravity.isCustom)
        return bill.UpdateUps();

    FlatSpace flat;
    flat.Init(gravity.up);
    Quat &rotation = bill.GetPhysics().mainRot;
    const Quat original = rotation;
    flat.BodyRotationToFlat(rotation);
    const int airborne = bill.UpdateUps();
    rotation = original;
    if (airborne) {
        Kart::Movement &movement = bill.GetMovement();
        flat.ToWorld(movement.bulletUp);
        movement.up = movement.bulletUp;
    }
    return airborne;
}
kmCall(0x8057d434, BulletUp);

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar
