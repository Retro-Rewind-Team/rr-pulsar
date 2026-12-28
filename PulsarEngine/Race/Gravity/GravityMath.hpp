#ifndef _PULSAR_GRAVITY_MATH_
#define _PULSAR_GRAVITY_MATH_

#include <kamek.hpp>
#include <MarioKartWii/Math/Vector.hpp>
#include <core/egg/Math/Math.hpp>
#include <core/rvl/mtx/mtx.hpp>

namespace Pulsar {
namespace Race {
namespace Gravity {
namespace GMath {

// match the minimum squared length used by the game
static const float VANILLA_MIN_LENGTH_SQ = 1.1920929e-07f;

static inline Vec3 WorldUp() {
    return Vec3(0.0f, 1.0f, 0.0f);
}
static inline Vec3 WorldRight() {
    return Vec3(1.0f, 0.0f, 0.0f);
}
static inline Vec3 WorldForward() {
    return Vec3(0.0f, 0.0f, 1.0f);
}

static inline float Lerp(float from, float to, float progress) {
    return from + (to - from) * progress;
}

static inline float SmoothStep(float progress) {
    return progress * progress * (3.0f - 2.0f * progress);
}

static inline float Dot(const Vec3 &a, const Vec3 &b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline float HeightAlong(const Vec3 &v, const Vec3 &up) {
    return Dot(v, up);
}

static inline void Set(Vec3 &v, float x, float y, float z) {
    v.x = x;
    v.y = y;
    v.z = z;
}

static inline void Sub(Vec3 &out, const Vec3 &a, const Vec3 &b) {
    out.x = a.x - b.x;
    out.y = a.y - b.y;
    out.z = a.z - b.z;
}

static inline void Cross(Vec3 &out, const Vec3 &a, const Vec3 &b) {
    MTX::PSVECCrossProduct(&a, &b, &out);
}

static inline void AddScaled(Vec3 &v, const Vec3 &direction, float amount) {
    v.x += direction.x * amount;
    v.y += direction.y * amount;
    v.z += direction.z * amount;
}

static inline void Add(Vec3 &v, const Vec3 &add) {
    v.x += add.x;
    v.y += add.y;
    v.z += add.z;
}

static inline void SetToSum(Vec3 &out, const Vec3 &a, const Vec3 &b) {
    out.x = a.x + b.x;
    out.y = a.y + b.y;
    out.z = a.z + b.z;
}

static inline void Scale(Vec3 &v, float factor) {
    v.x *= factor;
    v.y *= factor;
    v.z *= factor;
}

static inline void SetScaled(Vec3 &out, const Vec3 &direction, float amount) {
    Set(out, direction.x * amount, direction.y * amount, direction.z * amount);
}

static inline void MixDirections(Vec3 &out, const Vec3 &a, const Vec3 &b, float weightOfA) {
    out.x = weightOfA * a.x + (1.0f - weightOfA) * b.x;
    out.y = weightOfA * a.y + (1.0f - weightOfA) * b.y;
    out.z = weightOfA * a.z + (1.0f - weightOfA) * b.z;
}

static inline float LengthSq(const Vec3 &v) {
    return Dot(v, v);
}

static inline bool IsWorldUp(const Vec3 &up) {
    return up.x == 0.0f && up.y == 1.0f && up.z == 0.0f;
}

static inline void Flatten(Vec3 &v, const Vec3 &up) {
    AddScaled(v, up, -Dot(v, up));
}
static inline void SetHeight(Vec3 &v, const Vec3 &up, float height) {
    AddScaled(v, up, height - Dot(v, up));
}
static inline void KeepOnlyPartAlongUp(Vec3 &out, const Vec3 &v, const Vec3 &up) {
    SetScaled(out, up, HeightAlong(v, up));
}

// leaves near-zero vectors unchanged
bool Normalize(Vec3 &v);

void AnyPerpendicular(Vec3 &out, const Vec3 &direction);

// axis must be perpendicular to the input direction
void TurnAround(Vec3 &out, const Vec3 &from, const Vec3 &axis, float angle);

// parallel and opposite directions have no unique turn axis
bool TurnAxis(Vec3 &axis, float &sinAngle, const Vec3 &from, const Vec3 &to);

// use the hint axis for a half turn
void BlendDirection(Vec3 &out, const Vec3 &from, const Vec3 &to, float progress, const Vec3 *hintAxis);

// guide near flips through the body up so the blend follows the loop
void BlendDirectionVia(Vec3 &out, const Vec3 &from, const Vec3 &to, float progress, const Vec3 &via, const Vec3 *hintAxis);

static inline void QuatMul(Quat &out, const Quat &a, const Quat &b) {
    MTX::PSQUATMultiply(reinterpret_cast<const Quaternion *>(&a), reinterpret_cast<const Quaternion *>(&b), reinterpret_cast<Quaternion *>(&out));
}

static inline void QuatInverse(Quat &out, const Quat &rotation) {
    out.x = -rotation.x;
    out.y = -rotation.y;
    out.z = -rotation.z;
    out.w = rotation.w;
}

static inline void QuatRotate(Vec3 &out, const Quat &rotation, const Vec3 &v) {
    rotation.RotateVector(v, out);
}

static inline float QuatDot(const Quat &a, const Quat &b) {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

static inline void QuatNegate(Quat &q) {
    q.x = -q.x;
    q.y = -q.y;
    q.z = -q.z;
    q.w = -q.w;
}

void RotationBetween(Quat &out, const Vec3 &from, const Vec3 &to, const Vec3 &fallbackAxis);
void RotationFromAxes(Quat &out, const Vec3 &right, const Vec3 &up, const Vec3 &forward);
// both quaternions must be in the same hemisphere
void BlendRotation(Quat &out, const Quat &from, const Quat &to, float progress);

// rotate local up to +y for game functions that assume vertical gravity
struct FlatSpace {
    Quat worldToFlat;

    void Init(const Vec3 &up);

    void ToFlat(Vec3 &v) const {
        worldToFlat.RotateVector(v, v);
    }
    void ToWorld(Vec3 &v) const {
        worldToFlat.RotateVectorConjugate(v, v);
    }
    // rotate around a nearby pivot to limit rounding error
    void PointToFlat(Vec3 &point, const Vec3 &pivot) const;
    void PointToWorld(Vec3 &point, const Vec3 &pivot) const;
    // body to world orientation
    void BodyRotationToFlat(Quat &rotation) const;
    void BodyRotationToWorld(Quat &rotation) const;
    // world space rotations
    void TurnToFlat(Quat &turn) const;
    void TurnToWorld(Quat &turn) const;
};

}  // namespace GMath
}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar

#endif
