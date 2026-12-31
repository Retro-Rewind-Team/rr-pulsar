#include <Race/Gravity/GravityMath.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>

namespace Pulsar {
namespace Race {
namespace Gravity {
namespace GMath {

bool Normalize(Vec3 &v) {
    const float lengthSq = LengthSq(v);
    if (lengthSq <= 1.0e-12f)
        return false;
    const float inverseLength = 1.0f / EGG::Math::Sqrt(lengthSq);
    v.x *= inverseLength;
    v.y *= inverseLength;
    v.z *= inverseLength;
    return true;
}

void AnyPerpendicular(Vec3 &out, const Vec3 &direction) {
    if (direction.x > -0.6f && direction.x < 0.6f)
        Set(out, 1.0f, 0.0f, 0.0f);
    else
        Set(out, 0.0f, 0.0f, 1.0f);
    Flatten(out, direction);
    Normalize(out);
}

// the rotation axis is perpendicular to the input vector
void TurnAround(Vec3 &out, const Vec3 &from, const Vec3 &axis, float angle) {
    const float cosAngle = EGG::Math::Cos(angle);
    const float sinAngle = EGG::Math::Sin(angle);
    Vec3 sideways;
    Cross(sideways, axis, from);
    out.x = from.x * cosAngle + sideways.x * sinAngle;
    out.y = from.y * cosAngle + sideways.y * sinAngle;
    out.z = from.z * cosAngle + sideways.z * sinAngle;
    Normalize(out);
}

bool TurnAxis(Vec3 &axis, float &sinAngle, const Vec3 &from, const Vec3 &to) {
    Cross(axis, from, to);
    sinAngle = EGG::Math::Sqrt(LengthSq(axis));
    if (sinAngle <= 1.0e-6f)
        return false;
    const float inverseLength = 1.0f / sinAngle;
    axis.x *= inverseLength;
    axis.y *= inverseLength;
    axis.z *= inverseLength;
    return true;
}

static void PerpendicularAxis(Vec3 &axis, const Vec3 &from, const Vec3 *hint) {
    if (hint != nullptr) {
        axis = *hint;
        Flatten(axis, from);
        if (Normalize(axis))
            return;
    }
    AnyPerpendicular(axis, from);
}

void BlendDirection(Vec3 &out, const Vec3 &from, const Vec3 &to, float progress, const Vec3 *hintAxis) {
    const float cosAngle = Dot(from, to);
    Vec3 axis;
    float sinAngle;
    if (!TurnAxis(axis, sinAngle, from, to)) {
        if (cosAngle > 0.0f) {
            out = to;  // already the same direction
            return;
        }
        PerpendicularAxis(axis, from, hintAxis);  // exactly opposite
    }
    TurnAround(out, from, axis, EGG::Math::Atan2(sinAngle, cosAngle) * progress);
}

void BlendDirectionVia(Vec3 &out, const Vec3 &from, const Vec3 &to, float progress, const Vec3 &via, const Vec3 *hintAxis) {
    const float cosAngle = Dot(from, to);
    Vec3 viaFlat = via;
    Flatten(viaFlat, from);
    if (cosAngle > -0.9f || !Normalize(viaFlat)) {
        BlendDirection(out, from, to, progress, hintAxis);  // not a near-180 turn
        return;
    }
    Vec3 axis;
    float sinAngle;
    float angle;
    if (TurnAxis(axis, sinAngle, from, to)) {
        angle = EGG::Math::Atan2(sinAngle, cosAngle);
        Vec3 firstStep;
        Cross(firstStep, axis, from);
        if (Dot(firstStep, viaFlat) < 0.0f) {
            // take the longer arc when it passes through the guide vector
            Set(axis, -axis.x, -axis.y, -axis.z);
            angle = PIx2 - angle;
        }
    } else {
        angle = EGG::Math::Atan2(sinAngle, cosAngle);
        Cross(axis, from, viaFlat);
        Normalize(axis);
    }
    TurnAround(out, from, axis, angle * progress);
}

void RotationBetween(Quat &out, const Vec3 &from, const Vec3 &to, const Vec3 &fallbackAxis) {
    if (Dot(from, to) > -0.9f) {
        out.MakeVectorRotation(from, to);
        return;
    }
    // split near-opposite rotations into a half turn and a small correction
    Vec3 axis;
    PerpendicularAxis(axis, from, &fallbackAxis);
    Quat halfTurn;
    halfTurn.x = axis.x;
    halfTurn.y = axis.y;
    halfTurn.z = axis.z;
    halfTurn.w = 0.0f;
    const Vec3 flipped(-from.x, -from.y, -from.z);
    Quat smallTurn;
    smallTurn.MakeVectorRotation(flipped, to);
    QuatMul(out, smallTurn, halfTurn);
}

void RotationFromAxes(Quat &out, const Vec3 &right, const Vec3 &up, const Vec3 &forward) {
    Vec3 axes[3];
    axes[0] = right;
    axes[1] = up;
    axes[2] = forward;
    Item::GetQuatFromMat(&out, axes);
}

void BlendRotation(Quat &out, const Quat &from, const Quat &to, float progress) {
    MTX::C_QUATLerp(reinterpret_cast<const Quaternion *>(&from), reinterpret_cast<const Quaternion *>(&to), reinterpret_cast<Quaternion *>(&out), progress);
    MTX::PSQUATNormalize(reinterpret_cast<const Quaternion *>(&out), reinterpret_cast<Quaternion *>(&out));
}

void FlatSpace::Init(const Vec3 &up) {
    const Vec3 worldUp(0.0f, 1.0f, 0.0f);
    const Vec3 worldRight(1.0f, 0.0f, 0.0f);
    RotationBetween(worldToFlat, up, worldUp, worldRight);
}

void FlatSpace::PointToFlat(Vec3 &point, const Vec3 &pivot) const {
    Sub(point, point, pivot);
    ToFlat(point);
    point.x += pivot.x;
    point.y += pivot.y;
    point.z += pivot.z;
}

void FlatSpace::PointToWorld(Vec3 &point, const Vec3 &pivot) const {
    Sub(point, point, pivot);
    ToWorld(point);
    point.x += pivot.x;
    point.y += pivot.y;
    point.z += pivot.z;
}

void FlatSpace::BodyRotationToFlat(Quat &rotation) const {
    QuatMul(rotation, worldToFlat, rotation);
}

void FlatSpace::BodyRotationToWorld(Quat &rotation) const {
    Quat flatToWorld;
    QuatInverse(flatToWorld, worldToFlat);
    QuatMul(rotation, flatToWorld, rotation);
}

void FlatSpace::TurnToFlat(Quat &turn) const {
    Quat flatToWorld;
    QuatInverse(flatToWorld, worldToFlat);
    QuatMul(turn, worldToFlat, turn);
    QuatMul(turn, turn, flatToWorld);
}

void FlatSpace::TurnToWorld(Quat &turn) const {
    Quat flatToWorld;
    QuatInverse(flatToWorld, worldToFlat);
    QuatMul(turn, flatToWorld, turn);
    QuatMul(turn, turn, worldToFlat);
}

}  // namespace GMath
}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar
