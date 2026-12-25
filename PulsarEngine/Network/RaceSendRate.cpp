#include <kamek.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <Network/FroomCPUs.hpp>
#include <Network/RaceSendRate.hpp>
#include <Network/RemoteKarts.hpp>

/*
How often each opponent gets this console's RACE packets (positions, item throws and hits).

The network loop calls TrySendNextRACEPacket once per screen refresh. The vanilla function sends one packet to one opponent, and only if 17 ms have
passed since the last one. A refresh takes 16.7 ms, so that is often every second refresh: in a full room each opponent gets 3 to 5 packets a second.
In between, the game keeps driving the remote karts with their last inputs, and item events wait for the next packet.

Here every opponent gets a packet every few refreshes, evenly spaced. The loop already rebuilds each opponent's packet every refresh
(CombineSplitSendPackets), so this only sends more of them. The limit is the network loop: every packet sent or received waits for IOS, about 1.5 ms
and 3 ms in Dolphin, or some 400 packets a second in total. The rates below use less than two thirds of that.

A console whose loop still can't keep up halves its rate, twice if needed, and asks the others to do the same for it.
*/

extern "C" u32 VIGetRetraceCount();
extern "C" const void *DWCi_GetGT2Connection(u8 aid);

namespace Pulsar {
namespace Network {

static const u32 CHECK_REFRESHES = 120;  // how often the loop is checked: 2 seconds
static const u32 RECHECK_FRAMES = 480;  // the first halving gets this long to take effect

static volatile u32 loopSlowness = 0;
static volatile u8 consoleSlowness[12];

u32 GetLoopSlowness() {
    return loopSlowness;
}

void SetConsoleSlowness(u8 aid, u32 slowness) {
    if (aid < 12)
        consoleSlowness[aid] = static_cast<u8>(slowness);
}

// packets: how many it takes to send everyone one update
static u32 GetRefreshesPerUpdate(u32 packets) {
    if (packets <= 3)
        return 2;  // 30 updates a second
    if (packets <= 6)
        return 3;  // 20
    if (packets <= 8)
        return 4;  // 15
    if (packets <= 12)
        return 5;  // 12, a full room
    return (packets * 2 + 4) / 5;  // a host with CPU racers: at most 150 packets a second
}

// The host's updates carry the CPU racers too, two in each extra packet (see FroomCPUs.cpp)
static u32 GetPacketsPerUpdate(const RKNet::ControllerSub &sub) {
    if (sub.localAid != sub.hostAid)
        return 1;
    u32 cpus = 0;
    for (u32 playerId = 0; playerId < 12; ++playerId) {
        if (FroomCPUs::IsCPU(playerId))
            ++cpus;
    }
    return 1 + (cpus + 1) / 2;
}

// Counts how many refreshes the network loop missed. Only while a race is running and nobody joins or leaves, as loading and connecting keep any loop busy
static void CheckLoop(u32 retraces, u32 targets) {
    static u32 passes = 0;
    static u32 startRetraces = 0;
    static u32 startFrames = 0;
    static u32 startTargets = 0;
    static u32 halvedAt = 0;

    ++passes;
    const u32 refreshes = retraces - startRetraces;
    if (refreshes < CHECK_REFRESHES && targets == startTargets)
        return;

    const u32 raceFrames = GetRaceFrames();
    const bool isRacing = targets == startTargets && (raceFrames - startFrames) * 2 > refreshes;
    if (isRacing && loopSlowness == 0 && passes * 2 < refreshes) {
        loopSlowness = 1;
        halvedAt = raceFrames;
    } else if (isRacing && loopSlowness == 1 && passes * 5 < refreshes && GetFramesSinceStart() > RECHECK_FRAMES && raceFrames - halvedAt > RECHECK_FRAMES) {
        loopSlowness = 2;
    }
    startRetraces = retraces;
    startFrames = raceFrames;
    startTargets = targets;
    passes = 0;
}

static void SendRACEPackets(RKNet::Controller *self) {
    static u32 lastTurns[12];

    const u32 retraces = VIGetRetraceCount();
    const RKNet::ControllerSub &sub = self->subs[self->currentSub];
    const u32 targets = sub.availableAids & ~(1 << sub.localAid);
    CheckLoop(retraces, targets);

    u32 opponents = 0;
    for (u32 aids = targets; aids != 0; aids >>= 1) opponents += aids & 1;
    if (opponents == 0)
        loopSlowness = 0;
    const u32 distance = GetRefreshesPerUpdate(opponents * GetPacketsPerUpdate(sub));

    // Nobody uses the positions before the start or outside a race
    u32 minHalvings = loopSlowness;
    if (minHalvings == 0 && GetFramesSinceStart() == 0)
        minHalvings = 1;

    u32 slot = 0;
    for (u32 aid = 0; aid < 12; ++aid) {
        if ((targets & (1 << aid)) == 0) {
            consoleSlowness[aid] = 0;
            continue;
        }
        u32 halvings = consoleSlowness[aid];
        if (halvings < minHalvings)
            halvings = minHalvings;
        // Until a newcomer has its own connection to this console, DWCi_SendUnreliable relays through the host. Without this,
        // several players joining a running race flood the host
        if (halvings < 2 && DWCi_GetGT2Connection(aid) == nullptr)
            halvings = 2;

        // Based on refreshes and not on loop passes, so that a loop that has fallen behind still sends everyone an update in its next pass.
        // The slot spreads the opponents over the refreshes
        const u32 turn = (retraces + slot) / (distance << halvings);
        ++slot;
        if (turn == lastTurns[aid])
            continue;
        lastTurns[aid] = turn;
        self->SendAidNextRACEPacket(aid);
    }
}
kmBranch(0x80657e30, SendRACEPackets);  // replaces RKNet::Controller::TrySendNextRACEPacket

}  // namespace Network
}  // namespace Pulsar
