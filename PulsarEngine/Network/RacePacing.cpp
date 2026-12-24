#include <kamek.hpp>
#include <runtimeWrite.hpp>
#include <PulsarSystem.hpp>
#include <GlobalFunction.hpp>
#include <Dolphin/DolphinIOS.hpp>
#include <Network/FroomCPUs.hpp>
#include <Network/RaceLink.hpp>
#include <Network/RaceSocket.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <core/rvl/OS/OS.hpp>

kmRuntimeUse(0x80657e34);

namespace Pulsar {
namespace Network {

static const float MAX_RATE = 120.0f;  // packets per second to all peers together, nearby karts gain nothing above this
static const float START_RATE_WII = 32.0f;  // like the game, grows while the console keeps up
static const float START_RATE_PC = 60.0f;
static const float DEFAULT_LAP_SECONDS = 40.0f;
static const u32 COUNTDOWN_FRAMES = 240;

// Written on the game thread, read on the net thread.
static volatile bool s_isRacing = false;
static vu32 s_raceTick = 0;
static float s_weights[12];

static RacePacer s_pacer;
static bool s_isPacing = false;
static vu32 s_liveLatency[12];  // one word per aid, read by the game thread

static float GetLapSeconds(const Raceinfo &raceinfo, u32 playerCount) {
    float lead = 0.0f;
    for (u32 playerId = 0; playerId < playerCount; ++playerId) {
        if (raceinfo.players[playerId]->raceCompletion > lead)
            lead = raceinfo.players[playerId]->raceCompletion;
    }
    const float seconds = static_cast<float>(raceinfo.raceFrames - COUNTDOWN_FRAMES) / 60.0f;
    if (raceinfo.raceFrames < COUNTDOWN_FRAMES || seconds < 15.0f || lead < 1.1f)
        return DEFAULT_LAP_SECONDS;
    const float lapSeconds = seconds / (lead - 1.0f);
    if (lapSeconds < 15.0f)
        return 15.0f;
    return lapSeconds > 120.0f ? 120.0f : lapSeconds;
}

static void UpdateWeights(const RKNet::Controller &controller, const Raceinfo &raceinfo, const RacedataScenario &scenario) {
    const u32 playerCount = scenario.playerCount < 12 ? scenario.playerCount : 12;
    const u32 localAid = controller.subs[controller.currentSub].localAid;
    const float lapSeconds = GetLapSeconds(raceinfo, playerCount);
    float weights[12];
    for (u32 aid = 0; aid < 12; ++aid) weights[aid] = PACER_MIN_WEIGHT;

    bool isLocalRacing = false;
    if (!IsBattleMode(scenario.settings.gamemode)) {
        for (u32 localId = 0; localId < playerCount; ++localId) {
            const RaceinfoPlayer &local = *raceinfo.players[localId];
            if (controller.aidsBelongingToPlayerIds[localId] != localAid || FroomCPUs::IsCPU(localId) || (local.stateFlags & 0x12))
                continue;
            isLocalRacing = true;
            for (u32 playerId = 0; playerId < playerCount; ++playerId) {
                const RaceinfoPlayer &player = *raceinfo.players[playerId];
                const u32 aid = controller.aidsBelongingToPlayerIds[playerId];
                if (aid >= 12 || aid == localAid || FroomCPUs::IsCPU(playerId) || (player.stateFlags & 0x12))
                    continue;
                float gap = local.raceCompletion - player.raceCompletion;
                if (gap < 0.0f)
                    gap = -gap;
                // Lapped karts are on the same piece of road.
                if (scenario.settings.lapCount > 1 && gap < 100.0f) {
                    gap -= static_cast<float>(static_cast<s32>(gap));
                    if (gap > 0.5f)
                        gap = 1.0f - gap;
                }
                gap *= lapSeconds;
                const float weight = 1.0f / (1.0f + gap * gap);
                if (weight > weights[aid])
                    weights[aid] = weight;
            }
        }
    }
    for (u32 aid = 0; aid < 12; ++aid) s_weights[aid] = isLocalRacing ? weights[aid] : 1.0f;
}

static void UpdateRaceState() {
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const Raceinfo *raceinfo = Raceinfo::sInstance;
    const RacedataScenario &scenario = Racedata::sInstance->racesScenario;
    if (controller == nullptr || !IsOnlineMode(scenario.settings.gamemode) || scenario.settings.gametype == GAMETYPE_ONLINE_SPECTATOR
      || (raceinfo->stage != RACESTAGE_COUNTDOWN && raceinfo->stage != RACESTAGE_RACE)) {
        s_isRacing = false;
        return;
    }
    UpdateWeights(*controller, *raceinfo, scenario);
    s_raceTick = OS::GetTick();
    s_isRacing = true;
}
static RaceFrameHook RacePacingFrameHook(UpdateRaceState);

// Runs the replaced first instruction of TrySendNextRACEPacket, then the rest of it.
static asmFunc TrySendNextRACEPacketStock(RKNet::Controller *controller) {
    ASM(
        nofralloc;
        stwu r1, -0x30(r1);
        lis r12, __kAutoMap_0x80657e34 @h;
        ori r12, r12, __kAutoMap_0x80657e34 @l;
        mtctr r12;
        bctr;
    )
}

struct PacerLink {
    bool IsEmpty(u32 aid) const {
        return this->controller->fullSendPackets[aid]->packetSize == 0;
    }
    bool Send(u32 aid, RaceTrailer &trailer) {
        return RaceLink::Send(*this->controller, aid, trailer);
    }
    RKNet::Controller *controller;
};

static u32 GetMilliseconds() {
    return OS::TicksToMilliseconds(OS::GetTime());
}

float GetLiveLatency(u32 aid) {
    const u32 snapshot = aid < 12 ? s_liveLatency[aid] : 0;
    return snapshot ? RaceLatency::Read(snapshot, GetMilliseconds()) : 0.0f;
}

void OnRaceTrailer(u32 aid, const RaceTrailer &trailer) {
    if (s_isPacing)
        s_pacer.OnTrailer(aid, trailer, GetMilliseconds());
}

static bool CanPace(const RKNet::ControllerSub &sub, u32 peers) {
    const u32 raceTick = s_raceTick;  // before the clock, it may be written at any time
    // The timeout covers a race that is left without another race frame.
    if (peers == 0 || !s_isRacing || OS::GetTick() - raceTick > OS::GetTimerClock() / 2)
        return false;
    // Each send of a host with CPUs is several datagrams.
    return !(sub.localAid == sub.hostAid && System::sInstance->IsContext(PULSAR_FROOMCPUS) && FroomCPUs::roster.count != 0);
}

static void SendRACEPackets(RKNet::Controller *controller) {
    if (!RaceLink::HasNewFrame())
        return;
    const RKNet::ControllerSub &sub = controller->subs[controller->currentSub];
    const u32 peers = sub.availableAids & 0xFFF & ~(1 << sub.localAid);
    const bool wasPacing = s_isPacing;
    s_isPacing = CanPace(sub, peers);
    RaceSocket::SetRacing(s_isPacing);
    if (!s_isPacing) {
        if (wasPacing) {
            for (u32 aid = 0; aid < 12; ++aid) s_liveLatency[aid] = 0;
        }
        TrySendNextRACEPacketStock(controller);
        return;
    }

    const u32 now = GetMilliseconds();
    if (!wasPacing) {
        s_pacer.Reset(Dolphin::IsEmulator() ? START_RATE_PC : START_RATE_WII, MAX_RATE, now);
        RaceSocket::TakeRefusedSends();
    }
    if (RaceSocket::TakeRefusedSends() > 1)
        s_pacer.SetOverloaded();
    if (RaceLink::TakeUrgent())
        s_pacer.SetUrgent(s_weights);
    s_pacer.Advance(now, peers, sub.localAid == sub.hostAid ? peers : 1 << sub.hostAid, s_weights);
    for (u32 aid = 0; aid < 12; ++aid) s_liveLatency[aid] = (peers & (1 << aid)) ? s_pacer.GetLink(aid).latency.GetSnapshot(now) : 0;

    PacerLink link;
    link.controller = controller;
    s_pacer.Send(link, now);
}
kmBranch(0x80657e30, SendRACEPackets);

}  // namespace Network
}  // namespace Pulsar
