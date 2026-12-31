#include <kamek.hpp>
#include <MarioKartWii/Kart/KartLink.hpp>
#include <MarioKartWii/Kart/KartPhysics.hpp>
#include <MarioKartWii/CourseMgr.hpp>
#include <Settings/Settings.hpp>
#include <Race/Gravity/Gravity.hpp>
#include <Race/Gravity/GravityCameraUp.hpp>
#include <Race/Gravity/GravityMath.hpp>

namespace Pulsar {
namespace Race {
namespace Gravity {

using namespace GMath;

namespace {

const float LOOK_AHEAD_FRAMES = 32.0f;
const float MIN_LOOK_AHEAD_DISTANCE = 1350.0f;
const float PITCH_RATE = 0.17f;
const float ROLL_RATE = 0.095f;
const float HORIZON_PULL = 0.425f;
const float MAX_CAMERA_ANGLE = 32.0f * (PI / 180.0f);
const float SOFT_LIMIT_START = 0.6f;
const float SPRING_LIMIT_FACTOR = 2.0f;

// cancel the half-distance probe lead with the kart spring delay
const float MIN_KART_UP_RATE = 0.05f;
const float MAX_KART_UP_RATE = 1.0f;
float KartUpRate(float lookAheadFrames) {
    if (lookAheadFrames <= 8.0f / MAX_KART_UP_RATE)
        return MAX_KART_UP_RATE;
    const float rate = 8.0f / lookAheadFrames;
    return rate < MIN_KART_UP_RATE ? MIN_KART_UP_RATE : rate;
}

// lift the probe above kerbs while still following steep ramps
const float PROBE_LIFT = 80.0f;
const float PROBE_RADIUS = 50.0f;
const float MAX_LOOK_AHEAD_DISTANCE = 9000.0f;
const float MIN_LOOK_AHEAD_SPEED = 5.0f;
const u32 UP_SAMPLES = 12;
const u32 HALFWAY_SAMPLE = UP_SAMPLES / 2;
const u32 MOVES_PER_SAMPLE = 3;  // collision checks between two lookups
const float BLOCKED_MOVE_PORTION = 0.25f;
// only follow driveable surfaces
const KCLBitfield DRIVEABLE_TYPES = static_cast<KCLBitfield>(0x20E80FFF);

const float NEAR_FLIP_COS = -0.9f;
const float MIN_TURN_SPEED_SQ = 1.0e-6f;
const float SETTLED_ANGLE_SQ = 1.0e-8f;

// slide the probe along rising ground until it gets blocked
bool MoveProbe(Vec3 &probe, Vec3 &heading, float distance, bool &followedRoad) {
    Vec3 moved = probe;
    AddScaled(moved, heading, distance);

    CourseMgr *course = CourseMgr::sInstance;
    CollisionInfo info;
    info.objInfo = nullptr;  // the only field the check reads before it has filled it in
    KCLTypeHolder hitTypes;
    if (course != nullptr && course->IsCollidingNoTriangleCheck(moved, probe, DRIVEABLE_TYPES, &info, &hitTypes, 0, PROBE_RADIUS)) {
        Add(moved, info.minDistInAllDir);
        Add(moved, info.maxDistInAllDir);
        Vec3 alongRoad;
        Sub(alongRoad, moved, probe);
        const float blockedDistance = BLOCKED_MOVE_PORTION * distance;
        if (LengthSq(alongRoad) < blockedDistance * blockedDistance || !Normalize(alongRoad))
            return false;
        heading = alongRoad;
        followedRoad = true;
    }
    probe = moved;
    return true;
}

// avoid applying pitch twice when the road has already steered the probe
void TurnHeadingWithField(Vec3 &heading, const CameraUpSample &from, const CameraUpSample &to, bool followedRoad, const Vec3 &kartRight) {
    Quat turn;
    RotationBetween(turn, from.up, to.up, kartRight);
    if (!followedRoad)
        QuatRotate(heading, turn, heading);
    if (!from.hasForward || !to.hasForward)
        return;
    // path direction also captures lateral bends
    Vec3 carriedForward;
    QuatRotate(carriedForward, turn, from.forward);
    Quat bend;
    RotationBetween(bend, carriedForward, to.forward, to.up);
    QuatRotate(heading, bend, heading);
}

// fade the horizon correction near vertical to avoid a flip at the top of a loop
void AddBank(Vec3 &bank, const CameraUpSample &sample, const Vec3 &heading) {
    Vec3 right;
    Cross(right, sample.up, sample.hasForward ? sample.forward : heading);
    AddScaled(bank, right, right.y);
}

// average the full probe for the camera and its first half for the kart
float LookAheadUp(const Kart::Link &kart, Vec3 &up, Vec3 &halfwayUp) {
    const u8 playerIdx = kart.GetPlayerIdx();
    const Kart::Physics &physics = kart.GetPhysics();
    Vec3 probe = kart.GetPosition();
    CameraUpSample sampled;
    SampleCameraUpFor(playerIdx, probe, sampled);
    up = sampled.up;
    halfwayUp = sampled.up;

    Vec3 heading = physics.speed;
    const float speed = EGG::Math::Sqrt(LengthSq(heading));
    float distance = MIN_LOOK_AHEAD_DISTANCE;
    if (speed >= MIN_LOOK_AHEAD_SPEED) {
        Scale(heading, 1.0f / speed);
        distance += speed * LOOK_AHEAD_FRAMES;
    } else {
        QuatRotate(heading, physics.mainRot, WorldForward());
    }
    if (distance > MAX_LOOK_AHEAD_DISTANCE)
        distance = MAX_LOOK_AHEAD_DISTANCE;
    const float moveDistance = distance / static_cast<float>(UP_SAMPLES * MOVES_PER_SAMPLE);

    Vec3 kartRight;
    QuatRotate(kartRight, physics.mainRot, WorldRight());

    Vec3 bank(0.0f, 0.0f, 0.0f);
    AddBank(bank, sampled, heading);
    AddScaled(probe, GetKartGravity(playerIdx).up, PROBE_LIFT);
    bool isBlocked = false;
    for (u32 sample = 1; sample <= UP_SAMPLES; ++sample) {
        // keep sampling the last reachable point when blocked
        if (!isBlocked) {
            bool followedRoad = false;
            for (u32 move = 0; move < MOVES_PER_SAMPLE && !isBlocked; ++move) isBlocked = !MoveProbe(probe, heading, moveDistance, followedRoad);

            const CameraUpSample lastSampled = sampled;
            SampleCameraUpFor(playerIdx, probe, sampled);
            // a field boundary can change gravity without bending the road
            if (sampled.fieldId >= 0 && sampled.fieldId == lastSampled.fieldId)
                TurnHeadingWithField(heading, lastSampled, sampled, followedRoad, kartRight);
        }
        AddBank(bank, sampled, heading);
        const Vec3 averageSoFar = up;
        BlendDirection(up, averageSoFar, sampled.up, 1.0f / static_cast<float>(sample + 1), &kartRight);
        if (sample == HALFWAY_SAMPLE)
            halfwayUp = up;
    }
    // only the camera spring follows the bank
    Flatten(bank, up);
    AddScaled(up, bank, HORIZON_PULL / static_cast<float>(UP_SAMPLES + 1));
    Normalize(up);
    return distance / (speed < 1.0f ? 1.0f : speed);
}

// rotation vector in radians
void TurnTowards(Vec3 &turn, const Vec3 &up, const Vec3 &target, const Vec3 &turnSpeed, const Kart::Physics &physics) {
    const float cosAngle = Dot(up, target);
    Vec3 axis;
    float sinAngle;
    const bool hasAxis = TurnAxis(axis, sinAngle, up, target);
    float angle = EGG::Math::Atan2(sinAngle, cosAngle);
    if (cosAngle < NEAR_FLIP_COS) {
        // prefer the current turn direction when a half turn is ambiguous
        Vec3 preferredAxis = turnSpeed;
        Flatten(preferredAxis, up);
        if (LengthSq(preferredAxis) < MIN_TURN_SPEED_SQ) {
            Vec3 bodyUp;
            QuatRotate(bodyUp, physics.mainRot, WorldUp());
            Cross(preferredAxis, up, bodyUp);
        }
        if (!Normalize(preferredAxis)) {
            QuatRotate(preferredAxis, physics.mainRot, WorldRight());
            Flatten(preferredAxis, up);
            if (!Normalize(preferredAxis))
                AnyPerpendicular(preferredAxis, up);
        }
        if (!hasAxis) {
            axis = preferredAxis;
            angle = PI;
        } else if (Dot(axis, preferredAxis) < 0.0f) {
            axis = -axis;  // the long way round
            angle = PIx2 - angle;
        }
    } else if (!hasAxis) {
        Set(turn, 0.0f, 0.0f, 0.0f);  // already there
        return;
    }
    SetScaled(turn, axis, angle);
}

// exact step for a critically damped spring
void StepSpring(float &offset, float &speed, float rate) {
    // approximate exp(-rate)
    const float decay = 1.0f / (1.0f + rate + 0.48f * rate * rate + 0.235f * rate * rate * rate);
    const float pull = speed + rate * offset;
    speed = (speed - rate * pull) * decay;
    offset = (offset + pull) * decay;
}

// compress angles above the soft limit
float SoftLimit(float angle) {
    const float start = SOFT_LIMIT_START * MAX_CAMERA_ANGLE;
    if (angle <= start)
        return angle;
    const float room = MAX_CAMERA_ANGLE - start;
    const float over = (angle - start) / room;
    return start + room * over / EGG::Math::Sqrt(1.0f + over * over);
}

void PitchAndRollAxes(Vec3 &pitchAxis, Vec3 &rollAxis, const Vec3 &up, const Kart::Physics &physics) {
    QuatRotate(pitchAxis, physics.mainRot, WorldRight());
    Flatten(pitchAxis, up);
    if (!Normalize(pitchAxis))
        AnyPerpendicular(pitchAxis, up);
    Cross(rollAxis, up, pitchAxis);
}

void CameraUpFromSpring(EasedCameraUp &eased) {
    Vec3 axis;
    float sinAngle;
    if (!TurnAxis(axis, sinAngle, eased.kartUp, eased.springUp)) {
        eased.up = eased.kartUp;
        return;
    }

    float angle = EGG::Math::Atan2(sinAngle, Dot(eased.kartUp, eased.springUp));
    const float springLimit = SPRING_LIMIT_FACTOR * MAX_CAMERA_ANGLE;
    if (angle > springLimit) {
        angle = springLimit;
        TurnAround(eased.springUp, eased.kartUp, axis, angle);
    }
    TurnAround(eased.up, eased.kartUp, axis, SoftLimit(angle));
}

void EaseUp(Vec3 &up, Vec3 &turnSpeed, const Vec3 &target, const Kart::Physics &physics, float pitchRate, float rollRate) {
    Vec3 turnLeft;
    TurnTowards(turnLeft, up, target, turnSpeed, physics);
    Flatten(turnSpeed, up);  // up moved since last frame

    Vec3 pitchAxis, rollAxis;
    PitchAndRollAxes(pitchAxis, rollAxis, up, physics);

    float pitchOffset = -Dot(turnLeft, pitchAxis);
    float rollOffset = -Dot(turnLeft, rollAxis);
    float pitchSpeed = Dot(turnSpeed, pitchAxis);
    float rollSpeed = Dot(turnSpeed, rollAxis);
    const float oldPitchOffset = pitchOffset;
    const float oldRollOffset = rollOffset;
    StepSpring(pitchOffset, pitchSpeed, pitchRate);
    StepSpring(rollOffset, rollSpeed, rollRate);

    // snap to world up so the default camera can resume outside fields
    const bool isSettled = pitchOffset * pitchOffset + rollOffset * rollOffset < SETTLED_ANGLE_SQ && pitchSpeed * pitchSpeed + rollSpeed * rollSpeed < SETTLED_ANGLE_SQ;
    if (isSettled) {
        up = target;
        Set(turnSpeed, 0.0f, 0.0f, 0.0f);
        return;
    }

    Vec3 turn;
    SetScaled(turn, pitchAxis, pitchOffset - oldPitchOffset);
    AddScaled(turn, rollAxis, rollOffset - oldRollOffset);
    const float angle = EGG::Math::Sqrt(LengthSq(turn));
    if (Normalize(turn)) {
        const Vec3 oldUp = up;
        TurnAround(up, oldUp, turn, angle);
    }
    SetScaled(turnSpeed, pitchAxis, pitchSpeed);
    AddScaled(turnSpeed, rollAxis, rollSpeed);
}

}  // namespace

bool IsCameraUpEased() {
    return Settings::Mgr::Get().GetSettingValue(Settings::SETTING_GRAVITYCAMERA) == GRAVITYCAMERA_MK8D;
}

void StartCameraUp(const Kart::Link &kart, EasedCameraUp &eased) {
    LookAheadUp(kart, eased.springUp, eased.kartUp);
    Set(eased.turnSpeed, 0.0f, 0.0f, 0.0f);
    Set(eased.kartTurnSpeed, 0.0f, 0.0f, 0.0f);
    CameraUpFromSpring(eased);
}

void StepCameraUp(const Kart::Link &kart, EasedCameraUp &eased) {
    const Kart::Physics &physics = kart.GetPhysics();
    Vec3 target, kartTarget;
    const float kartUpRate = KartUpRate(LookAheadUp(kart, target, kartTarget));
    EaseUp(eased.springUp, eased.turnSpeed, target, physics, PITCH_RATE, ROLL_RATE);
    EaseUp(eased.kartUp, eased.kartTurnSpeed, kartTarget, physics, kartUpRate, kartUpRate);
    CameraUpFromSpring(eased);
}

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar
