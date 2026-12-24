#include <kamek.hpp>
#include <runtimeWrite.hpp>
#include <PulsarSystem.hpp>
#include <Network/FroomCPUs.hpp>
#include <Network/RaceLink.hpp>
#include <MarioKartWii/Kart/KartLink.hpp>
#include <MarioKartWii/Kart/KartPointers.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>

kmRuntimeUse(0x8058b494);
kmRuntimeUse(0x8058b9f8);

namespace Pulsar {
namespace Network {

// Moves remote karts towards where their owner should be now, instead of where the last packet left them.
// Receive side only, the packets are unchanged.
// Between packets the kart drives on the game's own physics with the owner's inputs, only the error left over is blended in.

class KartNetReceiver : public Kart::Link {
public:
    u8 unknown_0xc[0x10 - 0xc];
    u32 packetTimer;  // 0x10 raceFrames of the sender
    u32 prevPacketTimer;  // 0x14
    s32 packetGap;  // 0x18
    s32 framesSincePacket;  // 0x1c
    Vec positionDelta;  // 0x20 what is left to blend in
    Quaternion rotationDelta;  // 0x2c from the kart's rotation to the packet's, the game blends it in
    Vec targetPosition;  // 0x3c
    float rotationProgress;  // 0x48
    float speedDelta;  // 0x4c
    float lastDistance;  // 0x50
    u8 unknown_0x54[0x68 - 0x54];
    Vec position;  // 0x68
    Vec direction;  // 0x74
    float speed;  // 0x80
    float softSpeedLimit;  // 0x84
    float driftAngle;  // 0x88
    Quaternion rotation;  // 0x8c
    u8 unknown_0x9c[0xa6 - 0x9c];
    u16 state;  // 0xa6 0x400 respawning
};
size_assert(KartNetReceiver, 0xa8);

typedef void (*SetTargetFn)(KartNetReceiver *receiver, s32 frames);
typedef void (*AdjustFn)(KartNetReceiver *receiver);

struct RemoteTrack {
    // Clock
    bool hasClock;
    u32 firstFrame;
    u32 lastFrame;
    u32 windowFrame;
    u32 windowTimer;
    float rate;  // sender frames per local frame
    float delay;  // average, follows a slow or hitching console
    float startDelay;  // smallest of the first frames
    float liveLatency;  // frames, 0 while using the start estimate

    // Motion
    bool isMoving;
    Vec packetDirection;
    Vec positionError;  // what is left to blend in
    Vec velocityError;
    Vec correction;
    float packetHeight;
    float heightError;
};
static RemoteTrack tracks[12];

static const u32 START_FRAMES = 90;
static const u32 WINDOW_FRAMES = 60;
static const float DELAY_FRAMES = 60.0f;
static const s32 MAX_TURN_GAP = 45;
static const float MIN_LATENCY = 2.0f;
static const float MAX_LATENCY = 14.0f;
static const float USUAL_LATENCY = 6.0f;
static const float MAX_AGE = 30.0f;
static const float MAX_TURN = 0.06f;
static const float MAX_ANGLE = 1.0f;
static const float GAIN = 0.15f;
static const float VELOCITY_DECAY = 0.93f;
static const float MAX_CORRECTION = 50.0f;
static const float MAX_CORRECTION_CHANGE = 6.0f;
static const float HEIGHT_GAIN = 0.1f;
static const float MAX_HEIGHT_CORRECTION = 15.0f;
static const float MAX_CLIMB = 60.0f;

static inline float ClampFloat(float value, float min, float max) {
    return value < min ? min : (value > max ? max : value);
}

static inline float MinFloat(float a, float b) {
    return a < b ? a : b;
}

static inline float DotVec(const Vec &a, const Vec &b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static inline void AddScaled(Vec &dest, const Vec &src, float scale) {
    dest.x += src.x * scale;
    dest.y += src.y * scale;
    dest.z += src.z * scale;
}

static void Cross(const Vec &a, const Vec &b, Vec &dest) {
    dest.x = a.y * b.z - a.z * b.y;
    dest.y = a.z * b.x - a.x * b.z;
    dest.z = a.x * b.y - a.y * b.x;
}

// Small angles only
static void Rotate(Vec &vec, const Vec &axis, float angle) {
    Vec side;
    Cross(axis, vec, side);
    AddScaled(vec, vec, -0.5f * angle * angle);
    AddScaled(vec, side, angle);
}

static void LimitLength(Vec &vec, float max) {
    const float length = MTX::PSVECMag(&vec);
    if (length > max) {
        const float scale = max / length;
        vec.x *= scale;
        vec.y *= scale;
        vec.z *= scale;
    }
}

static void ResetTracks() {
    memset(&tracks[0], 0, sizeof(tracks));
}
static RaceLoadHook ResetRemoteKartTracks(ResetTracks);

static void ResetDisconnectedTracks() {
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    if (controller == nullptr)
        return;
    for (u32 playerId = 0; playerId < 12; ++playerId) {
        if ((controller->disconnectedPlayerIds & (1 << playerId)) != 0)
            memset(&tracks[playerId], 0, sizeof(RemoteTrack));
    }
}
static RaceFrameHook ResetDisconnectedRemoteKarts(ResetDisconnectedTracks);

static bool IsSmoothed(const KartNetReceiver &receiver, u32 playerId) {
    if (playerId >= 12 || (receiver.pointers->kartStatus->bitfield4 & 0x8) == 0)
        return false;
    const RacedataSettings &settings = Racedata::sInstance->racesScenario.settings;
    if (settings.gamemode != MODE_PRIVATE_VS && settings.gamemode != MODE_PUBLIC_VS)
        return false;
    if (settings.gametype == GAMETYPE_ONLINE_SPECTATOR)
        return false;
    return !System::sInstance->IsContext(PULSAR_MODE_BATTLEROYALE) && !FroomCPUs::IsCPU(playerId);
}

// The kart isn't driving normally, leave it to the game
static bool IsScripted(const KartNetReceiver &receiver) {
    const Kart::Status &status = *receiver.pointers->kartStatus;
    return (status.bitfield0 & 0x10) != 0  // oob
      || (status.bitfield1 & 0x861B) != 0  // hit, respawn, cannon, zipper
      || (status.bitfield2 & 0x8086000) != 0  // post respawn, vanished, bullet
      || (receiver.state & 0x400) != 0;
}

// Average one way time measured by the game while voting, 0 if unknown
static float GetMeasuredLatency(u32 playerId) {
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    if (controller == nullptr)
        return 0.0f;
    const u32 aid = controller->aidsBelongingToPlayerIds[playerId];
    if (aid >= 12)
        return 0.0f;
    const u64 time = controller->selectTime350DivTime3B0[aid];
    if (time < 5 || time > 600)
        return 0.0f;
    return ClampFloat(static_cast<float>(static_cast<u32>(time)) * 0.06f - 1.0f, MIN_LATENCY, MAX_LATENCY);
}

// The timers depend on both consoles starting together, so they never decide alone
static float GetStartLatency(const RemoteTrack &track, u32 playerId) {
    const float observed = ClampFloat(track.startDelay - 1.0f, MIN_LATENCY, MAX_LATENCY);
    const float measured = GetMeasuredLatency(playerId);
    if (measured == 0.0f)
        return (observed + USUAL_LATENCY) * 0.5f;
    const float low = MinFloat(observed, measured);
    const float high = observed < measured ? measured : observed;
    return ClampFloat(USUAL_LATENCY, low, high);  // median
}

static float GetLatency(RemoteTrack &track, u32 playerId) {
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const float live = controller ? GetLiveLatency(controller->aidsBelongingToPlayerIds[playerId]) : 0.0f;
    if (track.liveLatency == 0.0f) {
        const float start = GetStartLatency(track, playerId);
        if (live == 0.0f)
            return start;
        track.liveLatency = start;
    }

    // The echo excludes the wait for the next frame at each end, half a frame each on average.
    const float target = live > 0.0f ? ClampFloat(live * 0.06f + 1.0f, MIN_LATENCY, MAX_LATENCY) : GetStartLatency(track, playerId);
    const float latency = track.liveLatency + ClampFloat(target - track.liveLatency, -0.25f, 0.25f);
    track.liveLatency = live == 0.0f && latency == target ? 0.0f : latency;
    return latency;
}

static float GetPacketRate(const RemoteTrack &track) {
    return track.rate > 0.97f && track.rate < 1.03f ? 1.0f : track.rate;
}

static void UpdateClock(RemoteTrack &track, const KartNetReceiver &receiver, u32 now) {
    const float delay = static_cast<float>(static_cast<s32>(now - receiver.packetTimer));
    if (!track.hasClock || now < track.lastFrame) {
        track.hasClock = true;
        track.isMoving = false;
        track.firstFrame = now;
        track.windowFrame = now;
        track.windowTimer = receiver.packetTimer;
        track.rate = 1.0f;
        track.delay = delay;
        track.startDelay = delay;
        track.liveLatency = 0.0f;
    } else {
        const float local = static_cast<float>(now - track.lastFrame);
        track.delay += (1.0f - track.rate) * local;  // keeps growing when the sender is slow
        track.delay += MinFloat(local / DELAY_FRAMES, 1.0f) * (delay - track.delay);
        if (now - track.firstFrame < START_FRAMES)
            track.startDelay = MinFloat(track.startDelay, delay);

        const u32 elapsed = now - track.windowFrame;
        if (elapsed >= WINDOW_FRAMES) {
            const float ratio = static_cast<float>(receiver.packetTimer - track.windowTimer) / static_cast<float>(elapsed);
            track.rate += 0.5f * (ClampFloat(ratio, 0.8f, 1.2f) - track.rate);
            track.windowFrame = now;
            track.windowTimer = receiver.packetTimer;
        }
    }
    track.lastFrame = now;
}

// Frames of the sender since it wrote the packet
static float GetPacketAge(RemoteTrack &track, const KartNetReceiver &receiver, u32 playerId) {
    const float delay = static_cast<float>(static_cast<s32>(track.lastFrame - receiver.packetTimer));
    return ClampFloat(delay - track.delay + GetLatency(track, playerId), 0.0f, MAX_AGE) * GetPacketRate(track);
}

// Turn rate between the directions of the last two packets
static float GetTurn(const RemoteTrack &track, const Vec &direction, const Vec &up, s32 frames) {
    if (!track.isMoving || frames < 1 || frames > MAX_TURN_GAP)
        return 0.0f;
    const float dot = DotVec(track.packetDirection, direction);
    if (dot < -0.5f)
        return 0.0f;
    Vec cross;
    Cross(track.packetDirection, direction, cross);
    const float halfTan = DotVec(cross, up) / (1.0f + dot);
    const float angle = 2.0f * halfTan / (1.0f + 0.28f * halfTan * halfTan);
    return ClampFloat(angle / static_cast<float>(frames), -MAX_TURN, MAX_TURN);
}

// Turns the packet's rotation around the kart's up
static void TurnRotationDelta(Quaternion &delta, float angle) {
    const float half = 0.5f * angle;
    const float s = half * (1.0f - half * half / 6.0f);
    const float c = 1.0f - 0.5f * half * half;
    const Quaternion old = delta;
    delta.x = c * old.x + s * old.z;
    delta.y = c * old.y + s * old.w;
    delta.z = c * old.z - s * old.x;
    delta.w = c * old.w - s * old.y;
}

static void OnPacket(KartNetReceiver *receiver, s32 frames) {
    const SetTargetFn setTarget = reinterpret_cast<SetTargetFn>(kmRuntimeAddr(0x8058b494));
    const u32 playerId = receiver->GetPlayerIdx();
    if (!IsSmoothed(*receiver, playerId)) {
        setTarget(receiver, frames);
        return;
    }

    RemoteTrack &track = tracks[playerId];
    UpdateClock(track, *receiver, Raceinfo::sInstance->raceFrames);
    if (IsScripted(*receiver)) {
        track.isMoving = false;
        setTarget(receiver, frames);
        return;
    }

    // 0 frames makes no collision query, speed and rotation stay with the game
    setTarget(receiver, 0);
    memset(&receiver->positionDelta, 0, sizeof(Vec));

    const Kart::Physics &physics = *receiver->GetPhysicsHolder().physics;
    Vec error = receiver->position;
    AddScaled(error, physics.position, -1.0f);
    if (DotVec(error, error) < 1.0f)  // the game just teleported the kart onto the packet
        track.isMoving = false;

    // Where the owner is by now, on an arc
    const Vec up = receiver->pointers->kartMovement->smoothedUp;
    const float age = GetPacketAge(track, *receiver, playerId);
    const float angle = ClampFloat(GetTurn(track, receiver->direction, up, frames) * age, -MAX_ANGLE, MAX_ANGLE);
    Vec direction = receiver->direction;
    Rotate(direction, up, 0.5f * angle);
    AddScaled(error, direction, receiver->speed * age);
    AddScaled(error, physics.speed2, age);  // moving road or object
    AddScaled(error, physics.speed3, age);
    Rotate(direction, up, 0.5f * angle);
    TurnRotationDelta(receiver->rotationDelta, angle);

    float climb = 0.0f;
    if (track.isMoving && frames > 0)
        climb = ClampFloat((receiver->position.y - track.packetHeight) / static_cast<float>(frames), -MAX_CLIMB, MAX_CLIMB);
    track.packetHeight = receiver->position.y;
    track.heightError = receiver->position.y + climb * age - physics.position.y;

    if (!track.isMoving)
        memset(&track.correction, 0, sizeof(Vec));
    track.isMoving = true;
    track.packetDirection = receiver->direction;
    track.positionError = error;
    memset(&track.velocityError, 0, sizeof(Vec));
    AddScaled(track.velocityError, direction, receiver->speed);
    AddScaled(track.velocityError, physics.engineSpeed, -1.0f);
}
kmCall(0x80589b9c, OnPacket);

static void OnFrame(KartNetReceiver *receiver) {
    reinterpret_cast<AdjustFn>(kmRuntimeAddr(0x8058b9f8))(receiver);

    const u32 playerId = receiver->GetPlayerIdx();
    if (playerId >= 12 || !tracks[playerId].isMoving)
        return;
    RemoteTrack &track = tracks[playerId];
    if (IsScripted(*receiver)) {
        track.isMoving = false;
        return;
    }

    Kart::Physics &physics = *receiver->GetPhysicsHolder().physics;
    const Vec up = receiver->pointers->kartMovement->smoothedUp;

    // How much the owner outruns the local physics this frame
    const float rate = GetPacketRate(track);
    Vec step;
    memset(&step, 0, sizeof(step));
    AddScaled(step, track.velocityError, rate);
    AddScaled(step, physics.engineSpeed, rate - 1.0f);
    AddScaled(track.velocityError, track.velocityError, VELOCITY_DECAY - 1.0f);

    // On the ground the height stays with the local physics, like in the game
    Vec change = step;
    AddScaled(change, track.positionError, GAIN);
    AddScaled(change, up, -DotVec(change, up));
    LimitLength(change, MAX_CORRECTION);
    AddScaled(change, track.correction, -1.0f);
    LimitLength(change, MAX_CORRECTION_CHANGE);
    AddScaled(track.correction, change, 1.0f);
    AddScaled(track.correction, up, -DotVec(track.correction, up));

    AddScaled(track.positionError, step, 1.0f);
    AddScaled(track.positionError, track.correction, -1.0f);
    AddScaled(physics.position, track.correction, 1.0f);
    if ((receiver->pointers->kartStatus->bitfield0 & 0x40000) == 0) {  // in the air
        const float lift = ClampFloat(HEIGHT_GAIN * track.heightError, -MAX_HEIGHT_CORRECTION, MAX_HEIGHT_CORRECTION);
        physics.position.y += lift;
        track.heightError -= lift;
    }
    // The game's own blend also adds its step to the movement kept by the collision
    Vec *collisionMovement = reinterpret_cast<Vec *>(reinterpret_cast<u8 *>(receiver->pointers->kartCollision) + 0x3c);
    AddScaled(*collisionMovement, track.correction, 1.0f);
}
kmCall(0x80589eb8, OnFrame);

}  // namespace Network
}  // namespace Pulsar
