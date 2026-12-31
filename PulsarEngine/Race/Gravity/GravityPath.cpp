#include <kamek.hpp>
#include <core/nw4r/ut/Misc.hpp>
#include <Race/Gravity/Gravity.hpp>
#include <Race/Gravity/GravityMath.hpp>
#include <Race/Gravity/GravityPath.hpp>

namespace Pulsar {
namespace Race {
namespace Gravity {

using namespace GMath;
using nw4r::ut::Abs;

static const u8 PROGRESS_SEARCH_STEPS = 14;

static PathGate sGates[MAX_PATH_GATES];
static u8 sGateCount;
static s16 sGateOfArea[256];  // AREA index -> gate index, -1 if that AREA isn't a gate
static u8 sNextAreaOfGate[MAX_PATH_GATES];  // each gate's "next gate" setting, an AREA index
static u8 sFlagsOfGate[MAX_PATH_GATES];  // each gate's own FieldFlags

void ClearPathGates() {
    sGateCount = 0;
    for (u32 i = 0; i < 256; ++i) sGateOfArea[i] = -1;
}

u8 GetPathGateCount() {
    return sGateCount;
}

const PathGate &GetPathGate(u8 index) {
    return sGates[index];
}

void AddPathGate(u16 areaIdx, const AREA &area, const Vec3 &right, const Vec3 &up) {
    if (sGateCount >= MAX_PATH_GATES || areaIdx > 0xFF)
        return;
    PathGate &gate = sGates[sGateCount];
    gate.halfWidth = AREA_HALF_SIZE * Abs(area.scale.x);
    gate.height = AREA_HEIGHT * Abs(area.scale.y);
    if (gate.halfWidth <= 0.0f || gate.height <= 0.0f)
        return;

    // rebuild the forward axis after scaling
    Vec3 forward;
    Cross(forward, right, up);
    RotationFromAxes(gate.rotation, right, up, forward);

    gate.bottomCenter = area.position;
    gate.strength = StrengthFromSetting(area.setting1);
    gate.blendFrames = BlendFramesFromSetting(area.setting2);
    gate.nextGate = -1;
    gate.chainId = static_cast<s16>(areaIdx);
    gate.priority = area.priority;
    sFlagsOfGate[sGateCount] = static_cast<u8>(area.unknown_0x2e);
    sNextAreaOfGate[sGateCount] = area.enemyRouteId;
    sGateOfArea[areaIdx] = sGateCount;
    ++sGateCount;
}

// ignore links to missing gates
static void LinkGates() {
    for (u8 gateIdx = 0; gateIdx < sGateCount; ++gateIdx) {
        const s16 target = sGateOfArea[sNextAreaOfGate[gateIdx]];
        if (target >= 0 && target != gateIdx)
            sGates[gateIdx].nextGate = target;
    }

    // propagate the lowest area index through each chain, including closed loops
    for (u8 pass = 0; pass < sGateCount; ++pass) {
        bool changed = false;
        for (u8 gateIdx = 0; gateIdx < sGateCount; ++gateIdx) {
            const s16 nextIdx = sGates[gateIdx].nextGate;
            if (nextIdx < 0)
                continue;
            PathGate &gate = sGates[gateIdx];
            PathGate &next = sGates[nextIdx];
            const s16 lowest = gate.chainId < next.chainId ? gate.chainId : next.chainId;
            if (gate.chainId != lowest || next.chainId != lowest) {
                gate.chainId = lowest;
                next.chainId = lowest;
                changed = true;
            }
        }
        if (!changed)
            break;
    }
}

// half turn about local y
static void TurnGateAround(Quat &rotation) {
    const Quat original = rotation;
    rotation.x = -original.z;
    rotation.y = original.w;
    rotation.z = original.x;
    rotation.w = -original.y;
}

// orient each gate along the chain regardless of placement direction
static void FaceGatesAlongChain() {
    static bool facesBackwards[MAX_PATH_GATES];
    for (u8 gateIdx = 0; gateIdx < sGateCount; ++gateIdx) {
        Vec3 chainDirection(0.0f, 0.0f, 0.0f);
        for (u8 otherIdx = 0; otherIdx < sGateCount; ++otherIdx) {
            Vec3 step;
            if (otherIdx == gateIdx && sGates[gateIdx].nextGate >= 0) {
                Sub(step, sGates[sGates[gateIdx].nextGate].bottomCenter, sGates[gateIdx].bottomCenter);
                if (Normalize(step))
                    AddScaled(chainDirection, step, 1.0f);
            }
            if (sGates[otherIdx].nextGate == gateIdx) {
                Sub(step, sGates[gateIdx].bottomCenter, sGates[otherIdx].bottomCenter);
                if (Normalize(step))
                    AddScaled(chainDirection, step, 1.0f);
            }
        }
        Vec3 forward;
        QuatRotate(forward, sGates[gateIdx].rotation, WorldForward());
        facesBackwards[gateIdx] = Dot(forward, chainDirection) < 0.0f;
    }

    for (u8 gateIdx = 0; gateIdx < sGateCount; ++gateIdx) {
        if (facesBackwards[gateIdx])
            TurnGateAround(sGates[gateIdx].rotation);
    }
}

void FinishPathGates() {
    LinkGates();
    FaceGatesAlongChain();

    for (u8 gateIdx = 0; gateIdx < sGateCount; ++gateIdx) {
        u8 flags = 0;
        for (u8 otherIdx = 0; otherIdx < sGateCount; ++otherIdx) {
            if (sGates[otherIdx].chainId == sGates[gateIdx].chainId)
                flags |= sFlagsOfGate[otherIdx];
        }
        sGates[gateIdx].chainFlags = flags;
    }
}

void BuildPathSegment(PathSegment &out, const PathGate &start, const PathGate &end) {
    out.startCenter = start.bottomCenter;
    out.endCenter = end.bottomCenter;
    out.startRotation = start.rotation;
    out.endRotation = end.rotation;
    // keep both quaternions in the same hemisphere for shortest arc interpolation
    if (QuatDot(out.startRotation, out.endRotation) < 0.0f)
        QuatNegate(out.endRotation);

    // choose tangent lengths that approximate a circular arc through the gates
    Vec3 startToEnd, startFacing, endFacing;
    Sub(startToEnd, end.bottomCenter, start.bottomCenter);
    QuatRotate(startFacing, start.rotation, WorldForward());
    QuatRotate(endFacing, end.rotation, WorldForward());
    if (Dot(startFacing, startToEnd) < 0.0f)
        startFacing = -startFacing;
    if (Dot(endFacing, startToEnd) < 0.0f)
        endFacing = -endFacing;

    float cosBend = Dot(startFacing, endFacing);  // 1 = straight, 0 = a 90 degree bend
    if (cosBend < -1.0f)
        cosBend = -1.0f;
    if (cosBend > 1.0f)
        cosBend = 1.0f;
    const float cosHalfBend = EGG::Math::Sqrt(0.5f * (1.0f + cosBend));  // half-angle formula
    const float tangentLength = EGG::Math::Sqrt(LengthSq(startToEnd)) * (2.0f / (1.0f + cosHalfBend));
    out.startTangent = Vec3::MultiplyByScalar(tangentLength, startFacing);
    out.endTangent = Vec3::MultiplyByScalar(tangentLength, endFacing);

    out.startHalfWidth = start.halfWidth;
    out.endHalfWidth = end.halfWidth;
    out.startHeight = start.height;
    out.endHeight = end.height;
    out.startStrength = start.strength;
    out.endStrength = end.strength;
}

static void PathCenterAt(const PathSegment &segment, float progress, Vec3 &center) {
    const float progress2 = progress * progress;
    const float progress3 = progress2 * progress;
    const float atStart = 2.0f * progress3 - 3.0f * progress2 + 1.0f;
    const float leaveStart = progress3 - 2.0f * progress2 + progress;
    const float atEnd = -2.0f * progress3 + 3.0f * progress2;
    const float enterEnd = progress3 - progress2;

    Set(center, 0.0f, 0.0f, 0.0f);
    AddScaled(center, segment.startCenter, atStart);
    AddScaled(center, segment.startTangent, leaveStart);
    AddScaled(center, segment.endCenter, atEnd);
    AddScaled(center, segment.endTangent, enterEnd);
}

static inline void PathRotationAt(const PathSegment &segment, float progress, Quat &rotation) {
    BlendRotation(rotation, segment.startRotation, segment.endRotation, progress);
}

void GetPathSlice(const PathSegment &segment, float progress, PathSlice &out) {
    PathCenterAt(segment, progress, out.bottomCenter);
    Quat rotation;
    PathRotationAt(segment, progress, rotation);
    QuatRotate(out.right, rotation, WorldRight());
    QuatRotate(out.up, rotation, WorldUp());
    QuatRotate(out.forward, rotation, WorldForward());
    out.halfWidth = Lerp(segment.startHalfWidth, segment.endHalfWidth, progress);
    out.height = Lerp(segment.startHeight, segment.endHeight, progress);
    out.strength = Lerp(segment.startStrength, segment.endStrength, progress);
}

// signed distance to the slice plane
static float DistanceInFrontOfSlice(const PathSegment &segment, const Vec3 &pos, float progress) {
    Vec3 center, forward, offset;
    Quat rotation;
    PathCenterAt(segment, progress, center);
    PathRotationAt(segment, progress, rotation);
    QuatRotate(forward, rotation, WorldForward());
    Sub(offset, pos, center);
    return Dot(offset, forward);
}

bool FindPathProgress(const PathSegment &segment, const Vec3 &pos, float &progress) {
    // bisect where the position crosses the moving slice plane
    const float inFrontOfStart = DistanceInFrontOfSlice(segment, pos, 0.0f);
    const float inFrontOfEnd = DistanceInFrontOfSlice(segment, pos, 1.0f);
    if (inFrontOfStart == 0.0f) {
        progress = 0.0f;
        return true;
    }
    if (inFrontOfEnd == 0.0f) {
        progress = 1.0f;
        return true;
    }
    const bool startInFront = inFrontOfStart > 0.0f;
    if (startInFront == (inFrontOfEnd > 0.0f)) {
        // Same side of both gates.
        progress = (Abs(inFrontOfStart) <= Abs(inFrontOfEnd)) ? 0.0f : 1.0f;
        return false;
    }

    float low = 0.0f;
    float high = 1.0f;
    for (u8 i = 0; i < PROGRESS_SEARCH_STEPS; ++i) {
        const float middle = 0.5f * (low + high);
        if ((DistanceInFrontOfSlice(segment, pos, middle) > 0.0f) == startInFront)
            low = middle;
        else
            high = middle;
    }
    progress = 0.5f * (low + high);
    return true;
}

bool IsInsidePathSegment(const PathSegment &segment, const Vec3 &pos) {
    float progress;
    if (!FindPathProgress(segment, pos, progress))
        return false;
    PathSlice slice;
    GetPathSlice(segment, progress, slice);
    Vec3 offset;
    Sub(offset, pos, slice.bottomCenter);
    const float sideways = Dot(offset, slice.right);
    const float height = Dot(offset, slice.up);
    return Abs(sideways) <= slice.halfWidth && height >= 0.0f && height <= slice.height;
}

void GetPathSegmentBounds(const PathSegment &segment, Vec3 &center, float &radiusSq) {
    // pad the sampled bounds by 20% for the curve between slices
    static const u8 SAMPLES = 9;
    static const u8 CORNERS = SAMPLES * 4;
    Vec3 corners[CORNERS];
    for (u8 i = 0; i < SAMPLES; ++i) {
        PathSlice slice;
        GetPathSlice(segment, static_cast<float>(i) / static_cast<float>(SAMPLES - 1), slice);
        for (u8 corner = 0; corner < 4; ++corner) {
            Vec3 &point = corners[i * 4 + corner];
            point = slice.bottomCenter;
            AddScaled(point, slice.right, (corner & 1) ? slice.halfWidth : -slice.halfWidth);
            AddScaled(point, slice.up, (corner & 2) ? slice.height : 0.0f);
        }
    }

    Vec3 middle(0.0f, 0.0f, 0.0f);
    for (u8 i = 0; i < CORNERS; ++i) AddScaled(middle, corners[i], 1.0f / static_cast<float>(CORNERS));

    float farthestSq = 0.0f;
    for (u8 i = 0; i < CORNERS; ++i) {
        Vec3 offset;
        Sub(offset, corners[i], middle);
        const float distanceSq = LengthSq(offset);
        if (distanceSq > farthestSq)
            farthestSq = distanceSq;
    }
    center = middle;
    radiusSq = farthestSq * 1.2f * 1.2f;
}

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar
