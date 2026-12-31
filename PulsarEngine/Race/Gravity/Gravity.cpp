#include <kamek.hpp>
#include <core/nw4r/ut/Misc.hpp>
#include <MarioKartWii/Kart/KartManager.hpp>
#include <MarioKartWii/Kart/KartLink.hpp>
#include <MarioKartWii/Kart/KartPhysics.hpp>
#include <MarioKartWii/Kart/KartPointers.hpp>
#include <MarioKartWii/Kart/KartStatus.hpp>
#include <MarioKartWii/Kart/KartWheel.hpp>
#include <MarioKartWii/KMP/KMPManager.hpp>
#include <MarioKartWii/KMP/AREA.hpp>
#include <Race/Gravity/Gravity.hpp>
#include <Race/Gravity/GravityMath.hpp>
#include <Race/Gravity/GravityPath.hpp>

namespace Pulsar {
namespace Race {
namespace Gravity {

using namespace GMath;
using nw4r::ut::Abs;

static const u8 MAX_ZONES = 64;
static const float TELEPORT_DISTANCE_SQ = 2500.0f * 2500.0f;
static const u16 FALL_OUT_FRAMES = 90;
static const u32 STATUS_ON_GROUND = 0x40000;  // Kart::Status bitfield0
// prefer segments that contain the kart over nearby segments outside their gates
static const float NOT_IN_SEGMENT_PENALTY = 1.0e12f;

// linked segments share a field id so crossing a gate does not restart the blend
struct GravityZone {
    u8 mode;  // FieldMode
    s16 fieldId;  // AREA index, or the chain id for paths
    u8 priority;
    u8 flags;  // FieldFlags
    u16 blendFrames;
    float strength;
    // the bounds center also acts as the origin for radial gravity
    Vec3 center;
    float boundsRadiusSq;

    // volume only
    u8 volume;  // VolumeShape
    Vec3 bottomCenter;
    Vec3 right, up, forward;
    float halfWidth, halfHeight, halfDepth;

    // path only
    PathSegment path;
};

static GravityZone sZones[MAX_ZONES];
static u8 sZoneCount = 0;
static bool sZonesBuilt = false;
static const KMP::Manager *sZonesKmp = nullptr;

static void AddVolumeZone(u16 areaIdx, const AREA &area, u8 mode, const Vec3 &right, const Vec3 &up, const Vec3 &forward) {
    if (sZoneCount >= MAX_ZONES)
        return;
    GravityZone &zone = sZones[sZoneCount];
    zone.halfWidth = AREA_HALF_SIZE * Abs(area.scale.x);
    zone.halfHeight = AREA_HALF_SIZE * Abs(area.scale.y);
    zone.halfDepth = AREA_HALF_SIZE * Abs(area.scale.z);
    if (zone.halfWidth <= 0.0f || zone.halfHeight <= 0.0f || zone.halfDepth <= 0.0f)
        return;

    zone.bottomCenter = area.position;
    zone.right = right;
    zone.up = up;
    zone.forward = forward;
    // area positions are at the base of each volume
    zone.center = zone.bottomCenter;
    AddScaled(zone.center, zone.up, zone.halfHeight);
    zone.boundsRadiusSq = zone.halfWidth * zone.halfWidth + zone.halfHeight * zone.halfHeight + zone.halfDepth * zone.halfDepth;

    u8 volume = area.enemyRouteId;
    if (volume > VOLUME_SPHERE)
        volume = (area.shape == 1) ? VOLUME_CYLINDER : VOLUME_BOX;
    zone.volume = volume;
    zone.mode = mode;
    zone.strength = StrengthFromSetting(area.setting1);
    zone.blendFrames = BlendFramesFromSetting(area.setting2);
    zone.fieldId = static_cast<s16>(areaIdx);
    zone.priority = area.priority;
    zone.flags = static_cast<u8>(area.unknown_0x2e);
    ++sZoneCount;
}

static void AddPathZone(const PathGate &start, const PathGate &end) {
    GravityZone &zone = sZones[sZoneCount];
    zone.mode = FIELD_PATH;
    zone.volume = VOLUME_BOX;
    BuildPathSegment(zone.path, start, end);
    zone.strength = start.strength;
    zone.blendFrames = start.blendFrames;
    zone.fieldId = start.chainId;
    zone.priority = start.priority;
    zone.flags = start.chainFlags;
    GetPathSegmentBounds(zone.path, zone.center, zone.boundsRadiusSq);
    ++sZoneCount;
}

static void BuildZones() {
    sZoneCount = 0;
    sZonesBuilt = true;
    const KMP::Manager *kmp = KMP::Manager::sInstance;
    sZonesKmp = kmp;
    if (kmp == nullptr)
        return;

    // collect all gates before resolving links to later areas
    ClearPathGates();
    const u16 areaCount = kmp->GetAREACount();
    for (u16 areaIdx = 0; areaIdx < areaCount; ++areaIdx) {
        KMP::Holder<AREA> *holder = kmp->GetHolder<AREA>(areaIdx);
        if (holder == nullptr || holder->raw == nullptr)
            continue;
        const AREA &area = *holder->raw;
        if (area.type != AREA_TYPE)
            continue;

        Vec3 right = holder->xVector;
        Vec3 up = holder->yVector;
        Vec3 forward = holder->zVector;
        if (!Normalize(right) || !Normalize(up) || !Normalize(forward))
            continue;

        const u8 mode = (area.routeId < FIELD_MODE_COUNT) ? area.routeId : static_cast<u8>(FIELD_PARALLEL);
        if (mode == FIELD_PATH)
            AddPathGate(areaIdx, area, right, up);
        else
            AddVolumeZone(areaIdx, area, mode, right, up, forward);
    }

    FinishPathGates();
    const u8 gateCount = GetPathGateCount();
    for (u8 gateIdx = 0; gateIdx < gateCount && sZoneCount < MAX_ZONES; ++gateIdx) {
        const PathGate &gate = GetPathGate(gateIdx);
        if (gate.nextGate >= 0)
            AddPathZone(gate, GetPathGate(gate.nextGate));
    }
}

static inline void EnsureZones() {
    if (!sZonesBuilt || sZonesKmp != KMP::Manager::sInstance)
        BuildZones();
}

bool TrackHasFields() {
    EnsureZones();
    return sZoneCount != 0;
}

static bool ZoneContains(const GravityZone &zone, const Vec3 &pos) {
    Vec3 fromCenter;
    Sub(fromCenter, pos, zone.center);
    if (LengthSq(fromCenter) > zone.boundsRadiusSq)
        return false;
    if (zone.mode == FIELD_PATH)
        return IsInsidePathSegment(zone.path, pos);

    // normalize each axis to the range [-1, 1] inside the volume
    const float sideways = Dot(fromCenter, zone.right) / zone.halfWidth;
    const float upwards = Dot(fromCenter, zone.up) / zone.halfHeight;
    const float forwards = Dot(fromCenter, zone.forward) / zone.halfDepth;
    switch (zone.volume) {
        case VOLUME_CYLINDER:
            return upwards >= -1.0f && upwards <= 1.0f && sideways * sideways + forwards * forwards <= 1.0f;
        case VOLUME_SPHERE:
            return sideways * sideways + upwards * upwards + forwards * forwards <= 1.0f;
        default:
            return upwards >= -1.0f && upwards <= 1.0f && sideways >= -1.0f && sideways <= 1.0f && forwards >= -1.0f && forwards <= 1.0f;
    }
}

// prefer the current field on ties to avoid flicker in overlapping zones
static bool ZoneBeats(const GravityZone &zone, const GravityZone &best, s16 currentFieldId) {
    if (zone.priority != best.priority)
        return zone.priority > best.priority;
    return zone.fieldId == currentFieldId && best.fieldId != currentFieldId;
}

static s32 FindZone(const Vec3 &pos, s16 currentFieldId) {
    s32 bestIdx = -1;
    for (u8 zoneIdx = 0; zoneIdx < sZoneCount; ++zoneIdx) {
        const GravityZone &zone = sZones[zoneIdx];
        if (bestIdx >= 0 && !ZoneBeats(zone, sZones[bestIdx], currentFieldId))
            continue;
        if (ZoneContains(zone, pos))
            bestIdx = zoneIdx;
    }
    return bestIdx;
}

// airborne karts can still sample their takeoff field from outside its bounds
static void GravityInZone(const GravityZone &zone, const Vec3 &pos, Vec3 &up, float &strength, Vec3 *pathForward = nullptr) {
    strength = zone.strength;
    Vec3 awayFromCenter;
    switch (zone.mode) {
        case FIELD_PATH: {
            float progress;
            FindPathProgress(zone.path, pos, progress);
            PathSlice slice;
            GetPathSlice(zone.path, progress, slice);
            up = slice.up;
            strength = slice.strength;
            if (pathForward != nullptr)
                *pathForward = slice.forward;
            return;
        }
        case FIELD_POINT_ATTRACT:
        case FIELD_POINT_REPEL:
            Sub(awayFromCenter, pos, zone.center);
            break;
        case FIELD_AXIS_ATTRACT:
        case FIELD_AXIS_REPEL:
            Sub(awayFromCenter, pos, zone.bottomCenter);
            Flatten(awayFromCenter, zone.up);
            break;
        default:
            up = zone.up;
            return;
    }
    // fall back to the area axis at the center of a radial field
    if (!Normalize(awayFromCenter)) {
        up = zone.up;
        return;
    }
    if (zone.mode == FIELD_POINT_REPEL || zone.mode == FIELD_AXIS_REPEL)
        awayFromCenter = -awayFromCenter;
    up = awayFromCenter;
}

// use the nearest slice in the chain, preferring segments between their gates
static bool GravityInField(s16 fieldId, const Vec3 &pos, Vec3 &up, float &strength, Vec3 *pathForward = nullptr) {
    s32 bestIdx = -1;
    float bestProgress = 0.0f;
    float bestDistance = 0.0f;
    for (u8 zoneIdx = 0; zoneIdx < sZoneCount; ++zoneIdx) {
        const GravityZone &zone = sZones[zoneIdx];
        if (zone.fieldId != fieldId)
            continue;
        if (zone.mode != FIELD_PATH) {
            GravityInZone(zone, pos, up, strength);
            return true;
        }

        float progress;
        float penalty = 0.0f;
        if (!FindPathProgress(zone.path, pos, progress))
            penalty = NOT_IN_SEGMENT_PENALTY;
        PathSlice slice;
        GetPathSlice(zone.path, progress, slice);
        Vec3 sliceMiddle = slice.bottomCenter;
        AddScaled(sliceMiddle, slice.up, 0.5f * slice.height);
        Vec3 offset;
        Sub(offset, pos, sliceMiddle);
        const float distance = LengthSq(offset) + penalty;
        if (bestIdx < 0 || distance < bestDistance) {
            bestIdx = zoneIdx;
            bestProgress = progress;
            bestDistance = distance;
        }
    }
    if (bestIdx < 0)
        return false;

    PathSlice slice;
    GetPathSlice(sZones[bestIdx].path, bestProgress, slice);
    up = slice.up;
    strength = slice.strength;
    if (pathForward != nullptr)
        *pathForward = slice.forward;
    return true;
}

bool SampleGravityAt(const Vec3 &pos, Vec3 &upOut, float &strengthOut, u8 *flagsOut) {
    EnsureZones();
    if (sZoneCount != 0) {
        const s32 zoneIdx = FindZone(pos, -1);
        if (zoneIdx >= 0) {
            GravityInZone(sZones[zoneIdx], pos, upOut, strengthOut);
            if (flagsOut != nullptr)
                *flagsOut = sZones[zoneIdx].flags;
            return true;
        }
    }
    Set(upOut, 0.0f, 1.0f, 0.0f);
    strengthOut = 1.0f;
    if (flagsOut != nullptr)
        *flagsOut = 0;
    return false;
}

struct KartGravityTracker {
    KartGravity current;
    Vec3 lastPosition;
    Vec3 blendStartUp;
    float blendStartStrength;
    Vec3 cameraBlendStartUp;
    Vec3 flipGuideUp;  // the kart's own up when the blend started, decides which way a 180 turns
    u16 blendFrame, blendFrames;
    u16 cameraBlendFrame, cameraBlendFrames;
    u16 framesOutsideField;
    u8 fieldPriority;
    u8 fieldFlags;
    bool isTracking;  // false until the first frame, and after SnapToFieldNextFrame
    bool isRealigningInAir;
    bool keepsFieldInAir;
};

static KartGravityTracker sKarts[MAX_PLAYERS];
static const Kart::Physics *sPhysicsOfKart[MAX_PLAYERS];

static void ResetKart(KartGravityTracker &kart) {
    Set(kart.current.up, 0.0f, 1.0f, 0.0f);
    Set(kart.current.down, 0.0f, -1.0f, 0.0f);
    kart.current.strength = 1.0f;
    kart.current.fieldId = -1;
    kart.current.isCustom = false;
    kart.current.cameraUp = kart.current.up;
    kart.current.isCameraCustom = false;
    kart.blendStartUp = kart.current.up;
    kart.cameraBlendStartUp = kart.current.up;
    kart.flipGuideUp = kart.current.up;
    kart.blendStartStrength = 1.0f;
    Set(kart.lastPosition, 0.0f, 0.0f, 0.0f);
    kart.blendFrame = 0;
    kart.blendFrames = 0;
    kart.cameraBlendFrame = 0;
    kart.cameraBlendFrames = 0;
    kart.framesOutsideField = 0;
    kart.fieldPriority = 0;
    kart.fieldFlags = 0;
    kart.isTracking = false;
    kart.isRealigningInAir = false;
    kart.keepsFieldInAir = false;
}

static void ResetAll() {
    sZonesBuilt = false;
    sZonesKmp = nullptr;
    sZoneCount = 0;
    for (u8 i = 0; i < MAX_PLAYERS; ++i) {
        ResetKart(sKarts[i]);
        sPhysicsOfKart[i] = nullptr;
    }
}
static RaceLoadHook sGravityLoadHook(ResetAll);

static const KartGravity sNormalGravity = {Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, -1.0f, 0.0f), 1.0f, -1, false, Vec3(0.0f, 1.0f, 0.0f), false};

const KartGravity &GetKartGravity(u8 playerIdx) {
    if (playerIdx >= MAX_PLAYERS)
        return sNormalGravity;
    return sKarts[playerIdx].current;
}

const KartGravity &GetKartGravity(const Kart::Link &kart) {
    return GetKartGravity(kart.GetPlayerIdx());
}

const KartGravity *FindKartGravity(const Kart::Physics *physics) {
    if (physics == nullptr)
        return nullptr;
    for (u8 i = 0; i < MAX_PLAYERS; ++i) {
        if (sPhysicsOfKart[i] == physics)
            return &sKarts[i].current;
    }
    return nullptr;
}

void SnapToFieldNextFrame(u8 playerIdx) {
    if (playerIdx < MAX_PLAYERS)
        sKarts[playerIdx].isTracking = false;
}

bool HasFallenOutOfField(u8 playerIdx) {
    return playerIdx < MAX_PLAYERS && sKarts[playerIdx].framesOutsideField > FALL_OUT_FRAMES;
}

bool IsRealigningInAir(u8 playerIdx) {
    return playerIdx < MAX_PLAYERS && sKarts[playerIdx].isRealigningInAir;
}

void SampleCameraUpFor(u8 playerIdx, const Vec3 &pos, CameraUpSample &out) {
    Set(out.up, 0.0f, 1.0f, 0.0f);
    Set(out.forward, 0.0f, 0.0f, 0.0f);
    out.fieldId = -1;
    out.hasForward = false;
    EnsureZones();
    if (playerIdx >= MAX_PLAYERS || sZoneCount == 0)
        return;
    const KartGravityTracker &kart = sKarts[playerIdx];

    const s32 zoneIdx = FindZone(pos, kart.current.fieldId);
    const bool wouldChange = zoneIdx < 0 || (sZones[zoneIdx].fieldId != kart.current.fieldId && sZones[zoneIdx].priority <= kart.fieldPriority);
    u8 flags = 0;
    float strength;
    if (kart.keepsFieldInAir && wouldChange && GravityInField(kart.current.fieldId, pos, out.up, strength, &out.forward)) {
        out.fieldId = kart.current.fieldId;
        flags = kart.fieldFlags;
    } else if (zoneIdx >= 0) {
        GravityInZone(sZones[zoneIdx], pos, out.up, strength, &out.forward);
        out.fieldId = sZones[zoneIdx].fieldId;
        flags = sZones[zoneIdx].flags;
    }
    out.hasForward = LengthSq(out.forward) > 0.5f;
    if ((flags & FLAG_CAMERA_WORLD_UP) != 0)
        Set(out.up, 0.0f, 1.0f, 0.0f);
}

// use the previous field for the exit blend time
static u16 BlendFramesOfField(s16 fieldId) {
    for (u8 i = 0; i < sZoneCount; ++i) {
        if (sZones[i].fieldId == fieldId)
            return sZones[i].blendFrames;
    }
    return DEFAULT_BLEND_FRAMES;
}

static bool StepBlend(u16 &frame, u16 frames, float &progress) {
    if (frame >= frames)
        return false;
    ++frame;
    progress = SmoothStep(static_cast<float>(frame) / static_cast<float>(frames));
    return frame < frames;
}

void UpdateKartGravity(Kart::Link &kartLink) {
    const u8 playerIdx = kartLink.GetPlayerIdx();
    if (playerIdx >= MAX_PLAYERS)
        return;
    KartGravityTracker &kart = sKarts[playerIdx];
    sPhysicsOfKart[playerIdx] = &kartLink.GetPhysics();

    EnsureZones();
    if (sZoneCount == 0) {
        if (kart.current.isCustom || kart.current.fieldId >= 0)
            ResetKart(kart);
        return;
    }

    const Vec3 &pos = kartLink.GetPosition();

    // skip blending after a teleport
    Vec3 moved;
    Sub(moved, pos, kart.lastPosition);
    const bool teleported = kart.isTracking && LengthSq(moved) > TELEPORT_DISTANCE_SQ;
    kart.lastPosition = pos;
    const bool snap = !kart.isTracking || teleported;

    Vec3 targetUp;
    float targetStrength = 1.0f;
    Set(targetUp, 0.0f, 1.0f, 0.0f);
    const s32 zoneIdx = FindZone(pos, kart.current.fieldId);
    s16 newFieldId = (zoneIdx >= 0) ? sZones[zoneIdx].fieldId : static_cast<s16>(-1);
    u8 newPriority = (zoneIdx >= 0) ? sZones[zoneIdx].priority : 0;
    u8 newFlags = (zoneIdx >= 0) ? sZones[zoneIdx].flags : 0;

    // keep the takeoff field in midair unless a higher priority field takes over
    const Kart::Status *status = kartLink.pointers->kartStatus;
    const bool onGround = status == nullptr || (status->bitfield0 & STATUS_ON_GROUND) != 0;
    const bool canKeepField = !snap && !onGround && kart.current.fieldId >= 0 && (kart.fieldFlags & FLAG_RESET_ON_EXIT) == 0;
    const bool wouldChange = newFieldId != kart.current.fieldId && (zoneIdx < 0 || newPriority <= kart.fieldPriority);
    const bool keptField = canKeepField && wouldChange && GravityInField(kart.current.fieldId, pos, targetUp, targetStrength);
    if (keptField) {
        newFieldId = kart.current.fieldId;
        newPriority = kart.fieldPriority;
        newFlags = kart.fieldFlags;
    } else if (zoneIdx >= 0) {
        GravityInZone(sZones[zoneIdx], pos, targetUp, targetStrength);
    }

    // falls from walls and ceilings can miss the kill plane entirely
    if (keptField) {
        if (kart.framesOutsideField < 0xFFFF)
            ++kart.framesOutsideField;
    } else {
        kart.framesOutsideField = 0;
    }

    Vec3 targetCameraUp = targetUp;
    if ((newFlags & FLAG_CAMERA_WORLD_UP) != 0)
        Set(targetCameraUp, 0.0f, 1.0f, 0.0f);

    const Quat &bodyRotation = kartLink.GetPhysics().mainRot;
    if (snap || onGround)
        kart.isRealigningInAir = false;
    if (snap) {
        kart.isTracking = true;
        kart.blendFrame = 0;
        kart.blendFrames = 0;
        kart.cameraBlendFrame = 0;
        kart.cameraBlendFrames = 0;
        kart.framesOutsideField = 0;
    } else if (newFieldId != kart.current.fieldId) {
        if (!onGround)
            kart.isRealigningInAir = true;
        const u16 blendFrames = (zoneIdx >= 0) ? sZones[zoneIdx].blendFrames : BlendFramesOfField(kart.current.fieldId);
        kart.blendStartUp = kart.current.up;
        kart.blendStartStrength = kart.current.strength;
        kart.blendFrame = 0;
        kart.blendFrames = blendFrames;
        kart.cameraBlendStartUp = kart.current.cameraUp;
        kart.cameraBlendFrame = 0;
        kart.cameraBlendFrames = (blendFrames < CAMERA_MIN_BLEND_FRAMES) ? CAMERA_MIN_BLEND_FRAMES : blendFrames;
        QuatRotate(kart.flipGuideUp, bodyRotation, WorldUp());
    }
    kart.current.fieldId = newFieldId;
    kart.fieldPriority = newPriority;
    kart.fieldFlags = newFlags;
    kart.keepsFieldInAir = !onGround && newFieldId >= 0 && (newFlags & FLAG_RESET_ON_EXIT) == 0;

    // use the right axis for a half turn when the body is still aligned
    Vec3 kartRight;
    QuatRotate(kartRight, bodyRotation, WorldRight());

    float progress;
    if (StepBlend(kart.blendFrame, kart.blendFrames, progress)) {
        BlendDirectionVia(kart.current.up, kart.blendStartUp, targetUp, progress, kart.flipGuideUp, &kartRight);
        kart.current.strength = Lerp(kart.blendStartStrength, targetStrength, progress);
    } else {
        kart.current.up = targetUp;
        kart.current.strength = targetStrength;
    }

    if (StepBlend(kart.cameraBlendFrame, kart.cameraBlendFrames, progress))
        BlendDirectionVia(kart.current.cameraUp, kart.cameraBlendStartUp, targetCameraUp, progress, kart.flipGuideUp, &kartRight);
    else
        kart.current.cameraUp = targetCameraUp;
    kart.current.isCameraCustom = !IsWorldUp(kart.current.cameraUp);

    kart.current.down = -kart.current.up;
    kart.current.isCustom = !(IsWorldUp(kart.current.up) && kart.current.strength == 1.0f);
}

void RedirectWheelGravityVector(const Kart::WheelPhysicsHolder &holder, Vec3 &gravityVector) {
    const KartGravity &gravity = GetKartGravity(holder.GetPlayerIdx());
    if (!gravity.isCustom)
        return;
    gravityVector = Vec3::MultiplyByScalar(-gravityVector.y * gravity.strength, gravity.down);
}

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar
