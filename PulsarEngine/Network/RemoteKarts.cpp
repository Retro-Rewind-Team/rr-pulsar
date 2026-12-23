#include <kamek.hpp>
#include <core/egg/Math/Math.hpp>
#include <MarioKartWii/Kart/KartNetReceiver.hpp>
#include <MarioKartWii/Race/Raceinfo/Raceinfo.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <Network/FroomCPUs.hpp>
#include <Network/RaceSendRate.hpp>
#include <Network/RemoteKarts.hpp>

/*
How the other consoles' karts are moved here.

Between two packets the game drives a remote kart with the last inputs it received. When a packet arrives, it works out where the kart should be by now
(the packet's position, moved on along the packet's movement for some frames), then moves the shown kart there by 10% of the difference per frame.
Two things in the vanilla code keep the shown kart away from its real position:
- The correction is capped at 10 units per frame, about an eighth of a kart's speed. In a turn the shown kart drifts off faster than that and ends up
  two kart lengths off. The cap is 50 units now, which the game already uses for its stronger correction.
- The position is moved on by the time between the last two packets, not by how old the packet is, and by less the longer that time was. Now it is moved on
  by the packet's age. With a long way to go in a turn, a straight line would end beside the track, so the movement keeps turning (TurnDirection).

The age can't be read from the packet's timer, as no two consoles start their timers at the same moment. But each console can measure how far the other's
timer is behind its own when a packet arrives. In the sum of both numbers the difference between the timers cancels out, and what remains is the time for
both ways. Each console sends its number to the other in the race header (PulRH1::packetAge).
*/

namespace Pulsar {
namespace Network {

static const s32 DEFAULT_AGE = 4;  // frames, while the real one isn't known yet: about 45 ms of internet and the two consoles' own delay
static const s32 MAX_AGE = 18;  // frames, 300 ms
static const s32 MAX_FRAMES = 20;  // MAX_AGE and what a late packet adds; the vanilla limit
static const float AVERAGE_FRAMES = 45.0f;  // how far back the average arrival goes
static const float FAR_OFF_FRAMES = 6.0f;
static const float STALL_FRAMES = 60.0f;
static const float MAX_STEP_CHANGE = 5.0f;  // units: how much the correction may change from one frame to the next
static const float MAX_TURN = 0.06f;  // radians per frame: a kart that changes direction faster than that was hit
static const float TURN_FADE_START = 7.0f;  // frames: turning counts from this age on, fully from TURN_FADE_END on
static const float TURN_FADE_END = 12.0f;

struct Arrival {  // of one player's packets: this console's frame count minus the packet's timer
    s32 average;  // whole frames
    float fraction;  // the rest of the average
    float growth;  // of the average per frame: a console below 60 FPS falls behind more and more
    u8 farOffCount;  // packets in a row that were far from the average
    u8 toldAge;  // the same number for our packets, as that console sent it
    bool isKnown;
    bool isTold;
    bool hasDirection;
    Vec3 direction;  // of the last packet's movement
};
size_assert(Arrival, 0x20);  // floats have to stay aligned, a console crashes otherwise

struct Correction {
    Vec3 step;
    u32 frame;
};
size_assert(Correction, 0x10);

static Arrival arrivals[12];
static Correction corrections[12];
static volatile u32 raceFrames = 0;
static volatile u32 framesSinceStart = 0;  // read by the network thread
static s32 timerOffset = 0;  // raceFrames minus the timer of this console's own packets
static bool hasTimer = false;  // false for a spectator, who sends no timer

u32 GetRaceFrames() {
    return raceFrames;
}

u32 GetFramesSinceStart() {
    return framesSinceStart;
}

static void CountRaceFrame() {
    ++raceFrames;
    const Raceinfo *raceinfo = Raceinfo::sInstance;
    const bool hasStarted = raceinfo != nullptr && raceinfo->timerMgr != nullptr && raceinfo->stage >= RACESTAGE_RACE;
    framesSinceStart = hasStarted ? raceinfo->timerMgr->raceFrameCounter : 0;
}
static RaceFrameHook CountRaceFrameHook(CountRaceFrame);

static void ResetFramesSinceStart() {
    framesSinceStart = 0;
}
static SectionLoadHook ResetFramesSinceStartHook(ResetFramesSinceStart);

static void ResetArrivals() {
    memset(arrivals, 0, sizeof(arrivals));
    memset(corrections, 0, sizeof(corrections));
    hasTimer = false;
    framesSinceStart = 0;
}
static RaceLoadHook ResetArrivalsHook(ResetArrivals);

// The first human player of that console, 12 if there is none
static u32 GetPlayerOfAid(const RKNet::Controller &controller, u8 aid) {
    u32 playerId = 0;
    while (playerId < 12 && (controller.aidsBelongingToPlayerIds[playerId] != aid || FroomCPUs::IsCPU(playerId))) ++playerId;
    return playerId;
}

void WritePacketAge(PulRH1 &packet, u8 destAid) {
    timerOffset = static_cast<s32>(raceFrames - packet.timer);
    hasTimer = true;
    packet.packetAge = 0;
    packet.packetAgeStatus = static_cast<u8>(GetLoopSlowness());
    const u32 playerId = GetPlayerOfAid(*RKNet::Controller::sInstance, destAid);
    if (playerId < 12 && arrivals[playerId].isKnown) {
        packet.packetAge = static_cast<u8>(arrivals[playerId].average - timerOffset);
        packet.packetAgeStatus |= PACKET_AGE_KNOWN;
    }
}

static void ReadPacketAge(Arrival &arrival, u8 aid) {
    if (aid >= 12)
        return;
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const u32 buffer = controller->lastReceivedBufferUsed[aid][RKNet::PACKET_RACEHEADER1];
    if (buffer >= 2 || controller->splitReceivedRACEPackets[buffer][aid] == nullptr)
        return;
    const RKNet::PacketHolder<PulRH1> *holder = controller->splitReceivedRACEPackets[buffer][aid]->GetPacketHolder<PulRH1>();
    if (holder == nullptr || holder->packet == nullptr || holder->packetSize < PulRH1SizeBase)
        return;
    const u8 status = holder->packet->packetAgeStatus;
    const u32 slowness = status & ~PACKET_AGE_KNOWN;
    if (slowness > 2)
        return;
    SetConsoleSlowness(aid, slowness);
    if ((status & PACKET_AGE_KNOWN) == 0)
        return;
    arrival.toldAge = holder->packet->packetAge;
    arrival.isTold = true;
}

// Updates the average with a packet and returns how many frames later than usual it came. interval: frames since the packet before it
static s32 UpdateArrival(Arrival &arrival, s32 arrived, s32 interval) {
    const float passed = static_cast<float>(interval);
    const float expected = arrival.fraction + arrival.growth * passed;
    const float off = static_cast<float>(arrived - arrival.average) - expected;
    const bool isFarOff = off > FAR_OFF_FRAMES || off < -FAR_OFF_FRAMES;
    arrival.farOffCount = isFarOff ? arrival.farOffCount + 1 : 0;
    if (!arrival.isKnown || off > STALL_FRAMES || off < -STALL_FRAMES || arrival.farOffCount >= 3) {
        // The first packet, a console that stood still, or a connection whose delay has changed for good: start over
        arrival.isKnown = true;
        arrival.farOffCount = 0;
        arrival.average = arrived;
        arrival.fraction = 0.0f;
    } else {
        const float keep = AVERAGE_FRAMES / (AVERAGE_FRAMES + passed);
        arrival.fraction = expected + (1.0f - keep * keep) * off;
        arrival.growth += (1.0f - keep) * (1.0f - keep) * off / passed;
        if (arrival.growth > 1.0f)
            arrival.growth = 1.0f;
        if (arrival.growth < -1.0f)
            arrival.growth = -1.0f;
    }

    // The whole part only changes once the average has really moved, not back and forth around a half
    s32 moved = 0;
    if (arrival.fraction > 0.75f)
        moved = static_cast<s32>(arrival.fraction + 0.25f);
    else if (arrival.fraction < -0.75f)
        moved = -static_cast<s32>(0.25f - arrival.fraction);
    arrival.average += moved;
    arrival.fraction -= static_cast<float>(moved);
    return arrived - arrival.average;
}

// Half the time for both ways, in frames
static s32 GetUsualAge(const Arrival &arrival) {
    if (!arrival.isTold || !hasTimer)
        return DEFAULT_AGE;
    // The numbers wrap around at 256, their sum is small
    s32 bothWays = static_cast<u8>(static_cast<u8>(arrival.average - timerOffset) + arrival.toldAge);
    if (bothWays >= 248)
        bothWays = 0;  // just below 0
    if (bothWays > 120)
        return DEFAULT_AGE;
    const s32 age = (bothWays + 1) / 2;
    return age < MAX_AGE ? age : MAX_AGE;
}

// A turning kart moves along an arc, which ends straight ahead if the direction is turned by half of what the kart still turns.
// How fast it turns comes from the directions of this packet and the one before. Only for long ways, a short one is closer without
static void TurnDirection(Vec3 &direction, const Vec3 &before, s32 interval, s32 age) {
    const float ahead = static_cast<float>(age);
    if (interval > 12 || ahead <= TURN_FADE_START)
        return;
    const float along = before.x * direction.x + before.z * direction.z;
    const float across = before.x * direction.z - before.z * direction.x;
    if (along <= 0.0f || across > along || across < -along)
        return;
    const float tangent = across / along;
    const float turn = (tangent - tangent * tangent * tangent * (1.0f / 3.0f)) / static_cast<float>(interval);
    if (turn > MAX_TURN || turn < -MAX_TURN)
        return;
    float angle = turn * ahead * (0.5f - ahead * (1.0f / 120.0f));  // the further ahead, the less certain it still turns
    if (ahead < TURN_FADE_END)
        angle *= (ahead - TURN_FADE_START) / (TURN_FADE_END - TURN_FADE_START);
    const float square = angle * angle;
    const float sine = angle * (1.0f - square * (1.0f / 6.0f));
    const float cosine = 1.0f - square * (0.5f - square * (1.0f / 24.0f));
    const float x = direction.x * cosine - direction.z * sine;
    direction.z = direction.x * sine + direction.z * cosine;
    direction.x = x;
}

static void OnRemoteKartPacket(Kart::KartNetReceiver &kart, s32 interval) {
    const Vec3 packetDirection = kart.direction;
    s32 age = DEFAULT_AGE;
    const u8 playerId = kart.GetPlayerIdx();
    if (playerId < 12 && interval > 0) {
        const RKNet::Controller &controller = *RKNet::Controller::sInstance;
        Arrival &arrival = arrivals[playerId];
        const s32 lateness = UpdateArrival(arrival, static_cast<s32>(raceFrames - kart.timer), interval);

        // A CPU racer's packets come from the host and take as long as the host's own
        u32 sender = playerId;
        if (FroomCPUs::IsCPU(playerId))
            sender = GetPlayerOfAid(controller, controller.subs[controller.currentSub].hostAid);
        else
            ReadPacketAge(arrival, controller.aidsBelongingToPlayerIds[playerId]);
        age = (sender < 12 ? GetUsualAge(arrivals[sender]) : DEFAULT_AGE) + lateness;
        if (age < 0)
            age = 0;
        if (age > MAX_FRAMES)
            age = MAX_FRAMES;

        if (arrival.hasDirection)
            TurnDirection(kart.direction, arrival.direction, interval, age);
        arrival.direction = packetDirection;
        arrival.hasDirection = true;
    }
    kart.SetTarget(age);
    kart.direction = packetDirection;
}
kmCall(0x80589b9c, OnRemoteKartPacket);

// Called every frame with the correction the game is about to apply, which is already subtracted from positionError.
// The vanilla correction starts and turns around at full size with a packet, which shows as a jump: this limits how much it changes per frame and
// puts the rest back. Then it does what the replaced VEC3_rejUnit call did: it removes the part along "up", as karts are only corrected along the ground
static void SmoothCorrection(Vec3 *dest, const Vec3 *correction, const Vec3 *up, Kart::KartNetReceiver &kart) {
    Vec3 step = *correction;
    const u8 playerId = kart.GetPlayerIdx();
    if (playerId < 12) {
        Correction &last = corrections[playerId];
        if (raceFrames - last.frame > 1)
            memset(&last.step, 0, sizeof(Vec3));  // it wasn't corrected in the frame before
        Vec3 change;
        change.x = step.x - last.step.x;
        change.y = step.y - last.step.y;
        change.z = step.z - last.step.z;
        const float square = change.x * change.x + change.y * change.y + change.z * change.z;
        if (square > MAX_STEP_CHANGE * MAX_STEP_CHANGE) {
            const float excess = 1.0f - MAX_STEP_CHANGE * EGG::Math::FrSqrt(square);
            change.x *= excess;
            change.y *= excess;
            change.z *= excess;
            step.x -= change.x;
            step.y -= change.y;
            step.z -= change.z;
            kart.positionError.x += change.x;
            kart.positionError.y += change.y;
            kart.positionError.z += change.z;
        }
        last.step = step;
        last.frame = raceFrames;
    }
    const float along = step.x * up->x + step.y * up->y + step.z * up->z;
    dest->x = step.x - along * up->x;
    dest->y = step.y - along * up->y;
    dest->z = step.z - along * up->z;
}

asmFunc CallSmoothCorrection() {
    ASM(
      nofralloc;
      mr r6, r30;  // the KartNetReceiver
      b SmoothCorrection;)
}
kmCall(0x8058bb9c, CallSmoothCorrection);

kmWrite32(0x8058b584, 0x2c180014);  // cmpwi r24, 3 -> 20: count all frames in full, not only the first 3
kmWrite32(0x8058bab8, 0xc3ff006c);  // lfs f31, 0x18 (r31) -> 0x6c (r31): cap the correction at 50 units instead of 10

}  // namespace Network
}  // namespace Pulsar
