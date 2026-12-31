#ifndef _PULSAR_GRAVITY_PATH_
#define _PULSAR_GRAVITY_PATH_

#include <kamek.hpp>
#include <MarioKartWii/Math/Vector.hpp>
#include <MarioKartWii/KMP/AREA.hpp>

// a segment sweeps a rectangular gate along a curve. a slice is the gate at progress 0 to 1

namespace Pulsar {
namespace Race {
namespace Gravity {

static const u8 MAX_PATH_GATES = 64;

struct PathGate {
    Vec3 bottomCenter;  // the AREA's position
    Quat rotation;
    float halfWidth;
    float height;
    float strength;
    u16 blendFrames;
    s16 nextGate;  // -1 for the last gate
    s16 chainId;  // lowest AREA index in the chain
    u8 priority;
    u8 chainFlags;  // FieldFlags of every gate in the chain combined
};

struct PathSegment {
    // Hermite curve for the bottom centre.
    Vec3 startCenter, endCenter;
    Vec3 startTangent, endTangent;
    Quat startRotation, endRotation;
    float startHalfWidth, endHalfWidth;
    float startHeight, endHeight;
    float startStrength, endStrength;
};

struct PathSlice {
    Vec3 bottomCenter;
    Vec3 right, up, forward;
    float halfWidth, height;
    float strength;
};

void ClearPathGates();
void AddPathGate(u16 areaIdx, const AREA &area, const Vec3 &right, const Vec3 &up);
void FinishPathGates();
u8 GetPathGateCount();
const PathGate &GetPathGate(u8 index);

void BuildPathSegment(PathSegment &out, const PathGate &start, const PathGate &end);

void GetPathSlice(const PathSegment &segment, float progress, PathSlice &out);

// returns false and clamps to the nearer end outside the gate pair
bool FindPathProgress(const PathSegment &segment, const Vec3 &pos, float &progress);

bool IsInsidePathSegment(const PathSegment &segment, const Vec3 &pos);

void GetPathSegmentBounds(const PathSegment &segment, Vec3 &center, float &radiusSq);

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar

#endif
