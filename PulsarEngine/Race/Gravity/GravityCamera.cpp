#include <kamek.hpp>
#include <MarioKartWii/Kart/KartManager.hpp>
#include <MarioKartWii/Kart/KartPlayer.hpp>
#include <MarioKartWii/Kart/KartMovement.hpp>
#include <MarioKartWii/Kart/KartPhysics.hpp>
#include <MarioKartWii/3D/Camera/CameraMgr.hpp>
#include <MarioKartWii/3D/Camera/RaceCamera.hpp>
#include <MarioKartWii/Race/Racedata.hpp>
#include <MarioKartWii/CourseMgr.hpp>
#include <Race/Gravity/Gravity.hpp>
#include <Race/Gravity/GravityCameraUp.hpp>
#include <Race/Gravity/GravityMath.hpp>

// the chase camera runs in local gravity space. collision queries still use world coordinates

namespace Pulsar {
namespace Race {
namespace Gravity {

using namespace GMath;

namespace {

// RaceCamera::bitfield
const u16 FLAG_EXPLOSION_LOCK = 0x1;
const u16 FLAG_FIXED_UP = 0x4;  // set while RKCamera is in control (live view, replays, finish)

// OpeningPan::bitfield
const u16 OPENING_PAN_IN_PROGRESS = 0x2;

// The second side probe's no-bounce wall normal, at 0x88(r1) in the caller.
const u32 NO_BOUNCE_WALL_NORMAL_STACK_OFFSET = 0x88;

const float NO_HEIGHT_WRITTEN = -1.0e30f;

inline Vec3 &AsVec3(EGG::Vector3f &vector) {
    return static_cast<Vec3 &>(vector);
}

struct CameraFlatSpace {
    FlatSpace flat;
    Vec3 pivot;  // the kart's position

    void PointToFlat(Vec3 &point) const {
        flat.PointToFlat(point, pivot);
    }
    void PointToWorld(Vec3 &point) const {
        flat.PointToWorld(point, pivot);
    }
};

const CameraFlatSpace *sCameraFlatSpace = nullptr;

// track the explosion height lock as a world point so it follows changes in gravity
struct ExplosionLock {
    const RaceCamera *camera;
    Vec3 lockedPoint[2];
    float lastWrittenHeight[2];  // to notice when vanilla changes the lock height
};
const u32 EXPLOSION_LOCK_SLOTS = 16;
ExplosionLock sExplosionLocks[EXPLOSION_LOCK_SLOTS];
u32 sNextExplosionLockSlot = 0;

ExplosionLock *FindExplosionLock(const RaceCamera *camera) {
    for (u32 i = 0; i < EXPLOSION_LOCK_SLOTS; ++i) {
        if (sExplosionLocks[i].camera == camera)
            return &sExplosionLocks[i];
    }
    return nullptr;
}

ExplosionLock *FindOrAddExplosionLock(const RaceCamera *camera) {
    ExplosionLock *lock = FindExplosionLock(camera);
    if (lock != nullptr)
        return lock;
    lock = &sExplosionLocks[sNextExplosionLockSlot];
    sNextExplosionLockSlot = (sNextExplosionLockSlot + 1) % EXPLOSION_LOCK_SLOTS;
    lock->camera = camera;
    lock->lastWrittenHeight[0] = lock->lastWrittenHeight[1] = NO_HEIGHT_WRITTEN;
    return lock;
}

inline GameCamValues &CamValuesOf(RaceCamera *camera, u32 which) {
    return which == 0 ? camera->forwards : camera->backwards;
}

inline float &ExplosionLockHeight(RaceCamera *camera, u32 which) {
    return CamValuesOf(camera, which).unknown_0x20;
}

// reconstruct the lock when the game changes its height independently
ExplosionLock *SyncExplosionLocks(RaceCamera *camera) {
    ExplosionLock *lock = FindOrAddExplosionLock(camera);
    const Vec3 &cameraPos = AsVec3(camera->position);
    for (u32 i = 0; i < 2; ++i) {
        const float height = ExplosionLockHeight(camera, i);
        if (height != lock->lastWrittenHeight[i]) {
            Set(lock->lockedPoint[i], cameraPos.x, height, cameraPos.z);
            lock->lastWrittenHeight[i] = height;
        }
    }
    return lock;
}

// restore the original kart values exactly after each camera update
struct KartValuesForCamera {
    Kart::Movement *movement;
    Kart::Physics *physics;
    Kart::PhysicsHolder *physicsHolder;
    Kart::Zipper *zipper;
    Vec3 savedSmoothedUp, savedLastDir, savedCameraDir;
    Vec3 savedSpeed;
    Quat savedMainRot;
    Vec3 savedXAxis, savedZAxis;
    Vec3 savedZipperVec0, savedZipperVec1, savedZipperVec2;

    void TurnToFlat(Kart::Link *link, const CameraFlatSpace &cameraFlat) {
        movement = &link->GetMovement();
        physics = &link->GetPhysics();
        physicsHolder = &link->GetPhysicsHolder();
        zipper = &link->GetZipper();
        if (movement != nullptr) {
            savedSmoothedUp = movement->smoothedUp;
            savedLastDir = movement->lastDir;
            savedCameraDir = movement->unknown_0x80;
            cameraFlat.flat.ToFlat(movement->smoothedUp);
            cameraFlat.flat.ToFlat(movement->lastDir);
            cameraFlat.flat.ToFlat(movement->unknown_0x80);
        }
        if (physics != nullptr) {
            savedSpeed = physics->speed;
            savedMainRot = physics->mainRot;
            cameraFlat.flat.ToFlat(physics->speed);
            cameraFlat.flat.BodyRotationToFlat(physics->mainRot);
        }
        if (physicsHolder != nullptr) {
            savedXAxis = physicsHolder->xAxis;
            savedZAxis = physicsHolder->zAxis;
            cameraFlat.flat.ToFlat(physicsHolder->xAxis);
            cameraFlat.flat.ToFlat(physicsHolder->zAxis);
        }
        if (zipper != nullptr) {
            savedZipperVec0 = zipper->unknown_0x20[0];
            savedZipperVec1 = zipper->unknown_0x20[1];
            savedZipperVec2 = zipper->unknown_0x20[2];
            cameraFlat.flat.ToFlat(zipper->unknown_0x20[0]);
            cameraFlat.flat.ToFlat(zipper->unknown_0x20[1]);
            cameraFlat.flat.ToFlat(zipper->unknown_0x20[2]);
        }
    }

    void PutBackOriginals() const {
        if (movement != nullptr) {
            movement->smoothedUp = savedSmoothedUp;
            movement->lastDir = savedLastDir;
            movement->unknown_0x80 = savedCameraDir;
        }
        if (physics != nullptr) {
            physics->speed = savedSpeed;
            physics->mainRot = savedMainRot;
        }
        if (physicsHolder != nullptr) {
            physicsHolder->xAxis = savedXAxis;
            physicsHolder->zAxis = savedZAxis;
        }
        if (zipper != nullptr) {
            zipper->unknown_0x20[0] = savedZipperVec0;
            zipper->unknown_0x20[1] = savedZipperVec1;
            zipper->unknown_0x20[2] = savedZipperVec2;
        }
    }
};

const u32 CAMERA_POSITION_COUNT = 5;
const u32 CAMERA_DIRECTION_COUNT = 9;
const u32 CAM_VALUES_POSITION_COUNT = 4;
const u32 CAM_VALUES_DIRECTION_COUNT = 4;

void ListCameraVectors(RaceCamera *camera, Vec3 **positions, Vec3 **directions) {
    positions[0] = &AsVec3(camera->position);
    positions[1] = &AsVec3(camera->targetPosition);
    positions[2] = &camera->unknown_0xA0;
    positions[3] = &camera->unknown_0xAC;
    positions[4] = &camera->playerPos;
    directions[0] = &AsVec3(camera->targetDir);
    directions[1] = &camera->unknown_0xb8;
    directions[2] = &camera->unknown_0xc4;
    directions[3] = &camera->angleOfRotAroundPlayer;
    for (u32 i = 0; i < 5; ++i) directions[4 + i] = &camera->unknown_0x138[i];
}

void ListCamValuesVectors(GameCamValues &values, Vec3 **positions, Vec3 **directions) {
    positions[0] = &values.position;
    positions[1] = &values.prevPosition;
    positions[2] = &values.position2;
    positions[3] = &values.unknown_0xac;
    directions[0] = &values.addedRot;
    directions[1] = &values.unknown_0x50;
    directions[2] = &values.unknown_0x88;
    directions[3] = &values.unknown_0xB8;
}

void CameraToFlat(RaceCamera *camera, const CameraFlatSpace &cameraFlat) {
    Vec3 *positions[CAMERA_POSITION_COUNT];
    Vec3 *directions[CAMERA_DIRECTION_COUNT];
    ListCameraVectors(camera, positions, directions);
    for (u32 i = 0; i < CAMERA_POSITION_COUNT; ++i) cameraFlat.PointToFlat(*positions[i]);
    for (u32 i = 0; i < CAMERA_DIRECTION_COUNT; ++i) cameraFlat.flat.ToFlat(*directions[i]);
    cameraFlat.flat.TurnToFlat(camera->unknown_0x178);
    for (u32 which = 0; which < 2; ++which) {
        Vec3 *valuesPositions[CAM_VALUES_POSITION_COUNT];
        Vec3 *valuesDirections[CAM_VALUES_DIRECTION_COUNT];
        ListCamValuesVectors(CamValuesOf(camera, which), valuesPositions, valuesDirections);
        for (u32 i = 0; i < CAM_VALUES_POSITION_COUNT; ++i) cameraFlat.PointToFlat(*valuesPositions[i]);
        for (u32 i = 0; i < CAM_VALUES_DIRECTION_COUNT; ++i) cameraFlat.flat.ToFlat(*valuesDirections[i]);
    }
}

void CameraToWorld(RaceCamera *camera, const CameraFlatSpace &cameraFlat) {
    Vec3 *positions[CAMERA_POSITION_COUNT];
    Vec3 *directions[CAMERA_DIRECTION_COUNT];
    ListCameraVectors(camera, positions, directions);
    for (u32 i = 0; i < CAMERA_POSITION_COUNT; ++i) cameraFlat.PointToWorld(*positions[i]);
    for (u32 i = 0; i < CAMERA_DIRECTION_COUNT; ++i) cameraFlat.flat.ToWorld(*directions[i]);
    cameraFlat.flat.TurnToWorld(camera->unknown_0x178);
    for (u32 which = 0; which < 2; ++which) {
        Vec3 *valuesPositions[CAM_VALUES_POSITION_COUNT];
        Vec3 *valuesDirections[CAM_VALUES_DIRECTION_COUNT];
        ListCamValuesVectors(CamValuesOf(camera, which), valuesPositions, valuesDirections);
        for (u32 i = 0; i < CAM_VALUES_POSITION_COUNT; ++i) cameraFlat.PointToWorld(*valuesPositions[i]);
        for (u32 i = 0; i < CAM_VALUES_DIRECTION_COUNT; ++i) cameraFlat.flat.ToWorld(*valuesDirections[i]);
    }
}

void ExplosionLocksToFlat(RaceCamera *camera, ExplosionLock *lock, const CameraFlatSpace &cameraFlat, float *flatHeights) {
    for (u32 i = 0; i < 2; ++i) {
        Vec3 lockedPoint = lock->lockedPoint[i];
        cameraFlat.PointToFlat(lockedPoint);
        flatHeights[i] = lockedPoint.y;
        ExplosionLockHeight(camera, i) = lockedPoint.y;
    }
}

void ExplosionLocksToWorld(RaceCamera *camera, ExplosionLock *lock, const Vec3 &up, const float *flatHeights) {
    for (u32 i = 0; i < 2; ++i) {
        float &height = ExplosionLockHeight(camera, i);
        AddScaled(lock->lockedPoint[i], up, height - flatHeights[i]);
        height = lock->lockedPoint[i].y;
        lock->lastWrittenHeight[i] = height;
    }
}

// rotate the previous view with gravity so camera smoothing does not accumulate lag through loops
struct LastCameraUp {
    const RaceCamera *camera;
    const Kart::Link *kart;
    Vec3 up;
    EasedCameraUp eased;
    bool isEased;
};
const u32 LAST_CAMERA_UP_SLOTS = 16;
LastCameraUp sLastCameraUps[LAST_CAMERA_UP_SLOTS];
u32 sNextLastCameraUpSlot = 0;

LastCameraUp *FindLastCameraUp(const RaceCamera *camera) {
    for (u32 i = 0; i < LAST_CAMERA_UP_SLOTS; ++i) {
        if (sLastCameraUps[i].camera == camera)
            return &sLastCameraUps[i];
    }
    return nullptr;
}

void RememberCameraUp(const RaceCamera *camera, const Kart::Link *kart, const Vec3 &up) {
    LastCameraUp *last = FindLastCameraUp(camera);
    if (last == nullptr) {
        last = &sLastCameraUps[sNextLastCameraUpSlot];
        sNextLastCameraUpSlot = (sNextLastCameraUpSlot + 1) % LAST_CAMERA_UP_SLOTS;
        last->camera = camera;
    }
    last->kart = kart;
    last->up = up;
    last->isEased = false;
}

void ForgetCameraUp(const RaceCamera *camera) {
    LastCameraUp *last = FindLastCameraUp(camera);
    if (last != nullptr)
        last->camera = nullptr;
}

void GetCameraUp(const RaceCamera *camera, const Kart::Link *kart, Vec3 &up, Vec3 &kartUp) {
    LastCameraUp *last = FindLastCameraUp(camera);
    const bool isFollowing = last != nullptr && last->kart == kart;
    if (!IsCameraUpEased()) {
        const KartGravity &gravity = GetKartGravity(*kart);
        if (gravity.isCameraCustom)
            up = gravity.cameraUp;
        else
            up = WorldUp();
        kartUp = up;
        if (isFollowing)
            last->isEased = false;
        return;
    }
    if (isFollowing && last->isEased) {
        StepCameraUp(*kart, last->eased);
        up = last->eased.up;
        kartUp = last->eased.kartUp;
        return;
    }
    EasedCameraUp eased;
    StartCameraUp(*kart, eased);
    up = eased.up;
    kartUp = eased.kartUp;
    if (isFollowing) {
        last->eased = eased;
        last->isEased = true;
    }
}

void TurnCameraWithGravity(RaceCamera *camera, const Kart::Link *kart, const Vec3 &up, const Vec3 &pivot) {
    LastCameraUp *last = FindLastCameraUp(camera);
    if (last == nullptr || last->kart != kart) {
        RememberCameraUp(camera, kart, up);
        return;
    }
    const Vec3 lastUp = last->up;
    last->up = up;
    if (lastUp.x == up.x && lastUp.y == up.y && lastUp.z == up.z)
        return;

    CameraFlatSpace turn;
    const Vec3 fallbackAxis = WorldRight();  // only for a full 180 (online snaps)
    RotationBetween(turn.flat.worldToFlat, lastUp, up, fallbackAxis);
    turn.pivot = pivot;
    CameraToFlat(camera, turn);
}

inline s32 PlayerIdOf(const RaceCamera *camera) {
    return static_cast<s8>(camera->playerId);
}

Kart::Link *FollowedKart(const RaceCamera *camera) {
    u32 playerIdx = static_cast<u32>(PlayerIdOf(camera));
    const RaceCameraMgr *cameraMgr = RaceCameraMgr::sInstance;
    if ((cameraMgr != nullptr && cameraMgr->unknown_0x28[0] != 0) || Racedata::sInstance->racesScenario.settings.gamemode == MODE_CREDITS) {
        playerIdx = 0;
    }
    Kart::Player *player = Kart::Manager::sInstance->GetKartPlayer(playerIdx);
    return player;
}

bool IsOpeningPanRunning(const RaceCamera *camera) {
    const OpeningPan *openingPan = camera->openingPan;
    return openingPan != nullptr && (openingPan->bitfield & OPENING_PAN_IN_PROGRESS) != 0;
}

}  // namespace

static void CameraCalc(RaceCamera *camera, bool isPaused) {
    Kart::Link *kart = nullptr;
    Vec3 up = WorldUp();
    Vec3 kartUp = up;
    if (isPaused == 0 && TrackHasFields()) {
        if ((camera->bitfield & FLAG_FIXED_UP) == 0 && !IsOpeningPanRunning(camera)) {
            kart = FollowedKart(camera);
        }
        if (kart != nullptr) {
            GetCameraUp(camera, kart, up, kartUp);
            TurnCameraWithGravity(camera, kart, up, kart->GetPosition());
        } else {
            ForgetCameraUp(camera);
        }
    }

    if (IsWorldUp(up) && IsWorldUp(kartUp)) {
        camera->RaceCamera::Update(isPaused);
        if (isPaused == 0 && (camera->bitfield & FLAG_EXPLOSION_LOCK) != 0)
            SyncExplosionLocks(camera);
        return;
    }

    CameraFlatSpace cameraFlat;
    cameraFlat.flat.Init(up);
    cameraFlat.pivot = kart->GetPosition();

    ExplosionLock *lock = nullptr;
    float lockFlatHeights[2];
    if ((camera->bitfield & FLAG_EXPLOSION_LOCK) != 0) {
        lock = SyncExplosionLocks(camera);
    }

    // apply the camera lead to the kart pose before the game calculates the view
    CameraFlatSpace kartFlat = cameraFlat;
    if (kartUp.x != up.x || kartUp.y != up.y || kartUp.z != up.z) {
        Quat aheadOfKart;
        const Vec3 fallbackAxis = WorldRight();  // only for a full 180
        RotationBetween(aheadOfKart, kartUp, up, fallbackAxis);
        QuatMul(kartFlat.flat.worldToFlat, cameraFlat.flat.worldToFlat, aheadOfKart);
    }

    KartValuesForCamera kartValues;
    kartValues.TurnToFlat(kart, kartFlat);
    CameraToFlat(camera, cameraFlat);
    if (lock != nullptr)
        ExplosionLocksToFlat(camera, lock, cameraFlat, lockFlatHeights);

    sCameraFlatSpace = &cameraFlat;
    camera->RaceCamera::Update(isPaused);
    sCameraFlatSpace = nullptr;

    if (lock == nullptr && (camera->bitfield & FLAG_EXPLOSION_LOCK) != 0) {
        // a lock set during the update already uses local heights
        lock = FindOrAddExplosionLock(camera);
        for (u32 i = 0; i < 2; ++i) {
            Vec3 lockedPoint = AsVec3(camera->position);
            lockedPoint.y = ExplosionLockHeight(camera, i);
            cameraFlat.PointToWorld(lockedPoint);
            lock->lockedPoint[i] = lockedPoint;
            lockFlatHeights[i] = ExplosionLockHeight(camera, i);
        }
    }

    CameraToWorld(camera, cameraFlat);
    if (lock != nullptr)
        ExplosionLocksToWorld(camera, lock, up, lockFlatHeights);
    kartValues.PutBackOriginals();

    // rebuild the current view in world space and preserve the previous frame
    const EGG::Matrix34f oldMtx = camera->viewMatrixOld;
    camera->DoUpdateMatrix();
    camera->viewMatrixOld = oldMtx;
}

static void CameraLinkUpdate(CameraLink *cameraLink, bool isPaused) {
    CameraCalc(static_cast<RaceCamera *>(cameraLink), isPaused);
}
kmWritePointer(0x808b6c00, CameraLinkUpdate);  // battle camera, CameraLink vtable
kmWritePointer(0x808b6c8c, CameraCalc);  // race camera
kmWritePointer(0x808b6c0c, CameraCalc);  // battle camera

// sample the respawn position before the next kart update
static void CameraOnRespawn(RaceCamera *camera) {
    if (!TrackHasFields()) {
        camera->OnRespawn();
        return;
    }
    const s32 playerIdx = PlayerIdOf(camera);
    Kart::Link *kart = Kart::Manager::sInstance->GetKartPlayer(static_cast<u32>(playerIdx));
    Vec3 up;
    float strength;
    u8 flags;
    if (kart == nullptr || !SampleGravityAt(kart->GetPosition(), up, strength, &flags) || IsWorldUp(up) || (flags & FLAG_CAMERA_WORLD_UP) != 0) {
        camera->OnRespawn();
        ForgetCameraUp(camera);
        return;
    }
    ForgetCameraUp(camera);

    CameraFlatSpace cameraFlat;
    cameraFlat.flat.Init(up);
    cameraFlat.pivot = kart->GetPosition();

    KartValuesForCamera kartValues;
    kartValues.TurnToFlat(kart, cameraFlat);
    CameraToFlat(camera, cameraFlat);

    sCameraFlatSpace = &cameraFlat;
    camera->OnRespawn();
    sCameraFlatSpace = nullptr;

    CameraToWorld(camera, cameraFlat);
    kartValues.PutBackOriginals();
}
kmBranch(0x80590e38, CameraOnRespawn);  // tail call from Kart::Link, r3 is the camera
kmCall(0x805a217c, CameraOnRespawn);  // KartCamera::Init

static void CameraOnExplosion(RaceCamera *camera) {
    camera->OnExplosion();
    ExplosionLock *lock = FindOrAddExplosionLock(camera);
    const Vec3 &cameraPos = AsVec3(camera->position);
    for (u32 i = 0; i < 2; ++i) {
        lock->lockedPoint[i] = cameraPos;
        lock->lastWrittenHeight[i] = ExplosionLockHeight(camera, i);
    }
}
kmBranch(0x80590e80, CameraOnExplosion);  // tail call from Kart::Link, r3 is the camera

static inline void CollisionResultsToFlat(const CameraFlatSpace &cameraFlat, CollisionInfo *info) {
    cameraFlat.flat.ToFlat(info->dirToClosestTri);
    cameraFlat.flat.ToFlat(info->dirToClosestFloorTri);
    cameraFlat.flat.ToFlat(info->dirToClosestWallTri);
    cameraFlat.flat.ToFlat(info->unknown_0x3c);
}

static bool CameraTrackCollision(CourseMgr *course, const Vec3 *pos, const Vec3 *prevPos, KCLBitfield mask, CollisionInfo *info, KCLTypeHolder *kclFlags, u32 timeOffset, float radius) {
    const CameraFlatSpace *cameraFlat = sCameraFlatSpace;
    if (cameraFlat == nullptr)
        return course->IsCollidingNoTriangleCheck(*pos, *prevPos, mask, info, kclFlags, timeOffset, radius);
    Vec3 worldPos = *pos;
    Vec3 worldPrevPos = *prevPos;
    cameraFlat->PointToWorld(worldPos);
    cameraFlat->PointToWorld(worldPrevPos);
    const bool isColliding = course->IsCollidingNoTriangleCheck(worldPos, worldPrevPos, mask, info, kclFlags, timeOffset, radius);
    if (isColliding && info != nullptr)
        CollisionResultsToFlat(*cameraFlat, info);
    return isColliding;
}
kmCall(0x805a5e98, CameraTrackCollision);  // calcCollision
kmCall(0x805a58a8, CameraTrackCollision);  // side probe
kmCall(0x805a7934, CameraTrackCollision);  // calcCollision, battle

static bool CameraTrackCollisionNoBounce(
  CourseMgr *course, const Vec3 *pos, const Vec3 *prevPos, KCLBitfield mask, CollisionInfo *info, KCLTypeHolder *kclFlags, u32 timeOffset, u8 *callerStack, float radius) {
    const bool isColliding = CameraTrackCollision(course, pos, prevPos, mask, info, kclFlags, timeOffset, radius);
    const CameraFlatSpace *cameraFlat = sCameraFlatSpace;
    if (cameraFlat != nullptr && isColliding)
        cameraFlat->flat.ToFlat(*reinterpret_cast<Vec3 *>(callerStack + NO_BOUNCE_WALL_NORMAL_STACK_OFFSET));
    return isColliding;
}

// pass the caller stack to access the second wall normal
static asmFunc CameraTrackCollisionNoBounceThunk() {
    ASM(
        nofralloc;
        mr r10, r1;
        b CameraTrackCollisionNoBounce;)
}
kmCall(0x805a5bd4, CameraTrackCollisionNoBounceThunk);

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar
