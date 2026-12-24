#include <Network/RaceLink.hpp>
#include <Network/FroomCPUs.hpp>
#include <GlobalFunction.hpp>
#include <MarioKartWii/RKNet/PacketMgr.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <core/rvl/OS/OS.hpp>
#include <core/rvl/VI/VI.hpp>

namespace Pulsar {
namespace Network {
namespace RaceLink {

size_assert(RaceTrailer, 0xC);

static const u16 TRAILER_MAGIC = 0x5235;
static const u32 MAX_STALE_FRAMES = 600;
static const u32 MAX_STALE_DROPS = 8;
static const u8 EVENT_FREE = 0x10;
static const u32 ACTION_MASK = 0x5FFFFFFF;  // without mini-turbo releases
static const u16 STATUS_RESPAWN = 0x400;

// Written by the game thread, read by the network thread.
static vu32 s_exportCount = 0;
static vu32 s_exportTick = 0;
static vu32 s_urgentCount = 0;

// Network thread
static u32 s_idleCount = 0;
static u32 s_builtCount = 0;
static u32 s_passCount = 0;
static u32 s_urgentSeen = 0;
static bool s_hasNewFrame = true;

// What the last accepted packet of a peer said
struct Peer {
    u32 selectId;
    u32 timer;
    u32 acceptTick;
    u16 sequence;
    u8 drops;
    bool hasTrailer;
};
static Peer s_peers[12];

// ---- game thread: end of frame ----

struct LocalState {
    u32 action;
    u32 state;
    u32 item;
    bool isRespawning;
    bool isTricking;
    bool isFinished;
};
static LocalState s_local[2];
static u8 s_eventTypes[0x18];

static bool HasNewEvent(const RKNet::EVENTPacket &packet) {
    bool isNew = false;
    for (u32 i = 0; i < 0x18; ++i) {
        const u8 type = packet.entryTypes[i].value;
        if (type == s_eventTypes[i])
            continue;
        s_eventTypes[i] = type;
        if (type != EVENT_FREE && type != 0)
            isNew = true;
    }
    return isNew;
}

static void ReadLocalState(LocalState &state, const RKNet::PacketMgr &mgr, u32 hudSlotId) {
    // The section is a bit stream: status is at bit 308, action at 324, state at 356, trick at 388
    u32 words[4];
    memcpy(words, &mgr.sendRACEDATABuffers[hudSlotId]._[0x24], sizeof(words));
    const u32 status = (words[0] << 4 | words[1] >> 28) & 0xFFFF;
    state.action = (words[1] << 4 | words[2] >> 28) & ACTION_MASK;
    state.state = words[2] << 4 | words[3] >> 28;
    state.isTricking = (words[3] >> 25 & 7) != 0;
    state.isRespawning = (status & STATUS_RESPAWN) != 0;

    state.item = 0;
    const RKNet::ITEMHandler *itemHandler = RKNet::ITEMHandler::sInstance;
    if (itemHandler != nullptr) {
        const RKNet::ITEMPacket &item = itemHandler->toSendPackets[hudSlotId];
        state.item = item.storedItem << 24 | item.draggedItem << 16 | item.mode << 8 | item.tailMode;
    }
    const u32 playerId = Racedata::sInstance->GetPlayerIdOfLocalPlayer(hudSlotId);
    state.isFinished = playerId < 12 && (Raceinfo::sInstance->players[playerId]->stateFlags & 2) != 0;
}

static bool HasUrgentChange(const RKNet::PacketMgr &mgr) {
    bool isUrgent = HasNewEvent(mgr.sendEVENTBuffer);
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const u32 localCount = controller->subs[controller->currentSub].localPlayerCount;
    for (u32 i = 0; i < localCount && i < 2; ++i) {
        LocalState state;
        ReadLocalState(state, mgr, i);
        LocalState &last = s_local[i];
        if (state.action != last.action || state.state != last.state || state.item != last.item)
            isUrgent = true;
        if ((state.isRespawning && !last.isRespawning) || (state.isTricking && !last.isTricking) || (state.isFinished && !last.isFinished))
            isUrgent = true;
        last = state;
    }
    return isUrgent;
}

// Every section of this frame has been written once PacketMgr::Update returns.
static void ExportFrame(RKNet::PacketMgr *mgr) {
    mgr->Update();
    const RacedataScenario &scenario = Racedata::sInstance->racesScenario;
    if (!IsOnlineMode(scenario.settings.gamemode) || RKNet::Controller::sInstance == nullptr)
        return;
    // Hits, items, tricks and the finish
    if (scenario.settings.gametype != GAMETYPE_ONLINE_SPECTATOR && Raceinfo::sInstance->stage == RACESTAGE_RACE && HasUrgentChange(*mgr))
        ++s_urgentCount;
    s_exportTick = OS::GetTick();
    ++s_exportCount;
}
kmCall(0x80554f54, ExportFrame);

// ---- network thread: one pass per frame ----

static bool IsExporting() {
    const u32 count = s_exportCount;
    if (count == s_idleCount)
        return false;
    if (OS::GetTick() - s_exportTick < OS::GetTimerClock() / 8)
        return true;
    s_idleCount = count;
    return false;
}

static void BuildRACEPackets(RKNet::Controller *controller) {
    const u32 availableAids = controller->subs[controller->currentSub].availableAids;
    for (u32 aid = 0; aid < 12; ++aid) {
        if (!(availableAids & (1 << aid)))
            memset(&s_peers[aid], 0, sizeof(Peer));
    }

    s_hasNewFrame = true;
    if (IsExporting()) {
        const u32 count = s_exportCount;
        s_hasNewFrame = count != s_builtCount;
        if (!s_hasNewFrame)
            return;
        s_builtCount = count;
    }
    controller->CombineSplitSendPackets();
}
kmCall(0x80657998, BuildRACEPackets);

// Exports stay at 60 per second in 50Hz mode, the retrace does not.
static void WaitForNextPass() {
    if (!IsExporting()) {
        VI::WaitForRetrace();
        return;
    }
    const u32 start = OS::GetTick();
    do {
        OS::SleepTicks(OS::GetTimerClock() / 1000);
    } while (s_exportCount == s_passCount && OS::GetTick() - start < OS::GetTimerClock() / 25);
    s_passCount = s_exportCount;
}
kmCall(0x806579b0, WaitForNextPass);

bool HasNewFrame() {
    return s_hasNewFrame;
}

bool TakeUrgent() {
    const u32 count = s_urgentCount;
    const bool isUrgent = count != s_urgentSeen;
    s_urgentSeen = count;
    return isUrgent;
}

// ---- trailer ----

// The CRC and the size are taken from the holder afterwards, and it is cleared after every try.
bool Send(RKNet::Controller &controller, u32 aid, RaceTrailer &trailer) {
    RKNet::PacketHolder<void> &holder = *controller.fullSendPackets[aid];
    if (holder.packetSize + sizeof(RaceTrailer) <= holder.bufferSize) {
        trailer.magic = TRAILER_MAGIC;
        memcpy(static_cast<u8 *>(holder.packet) + holder.packetSize, &trailer, sizeof(trailer));
        holder.packetSize += sizeof(trailer);
    }
    return controller.SendAidNextRACEPacket(aid);
}

static bool ReadTrailer(const RKNet::RACEPacketHeader &header, u32 size, RaceTrailer &trailer) {
    u32 offset = 0;
    for (u32 i = 0; i < 8; ++i) offset += header.sizes[i];
    if (offset + sizeof(trailer) != size)
        return false;
    memcpy(&trailer, reinterpret_cast<const u8 *>(&header) + offset, sizeof(trailer));
    return trailer.magic == TRAILER_MAGIC;
}

static bool IsStale(const Peer &peer, bool hasTrailer, u16 sequence, u32 selectId, u32 timer, u32 now) {
    // A silent peer or a run of old packets means the old state is wrong, not the packet
    if (peer.drops >= MAX_STALE_DROPS || now - peer.acceptTick > OS::GetTimerClock())
        return false;
    if (hasTrailer && peer.hasTrailer)
        return static_cast<s16>(sequence - peer.sequence) <= 0;
    return selectId != 0 && selectId == peer.selectId && timer < peer.timer && peer.timer - timer <= MAX_STALE_FRAMES;
}

static bool AcceptPacket(const RKNet::RACEPacketHeader &header, u32 size, u32 aid) {
    if (aid >= 12)
        return true;
    RaceTrailer trailer;
    const bool hasTrailer = ReadTrailer(header, size, trailer);
    u32 selectId = 0;
    u32 timer = 0;
    if (header.sizes[0] == sizeof(header) && header.sizes[1] >= sizeof(RKNet::RACEHEADER1Packet) && size >= sizeof(header) + sizeof(RKNet::RACEHEADER1Packet)) {
        const RKNet::RACEHEADER1Packet &rh1 = *reinterpret_cast<const RKNet::RACEHEADER1Packet *>(&header + 1);
        selectId = rh1.selectId;
        timer = rh1.timer;
    }

    Peer &peer = s_peers[aid];
    const u32 now = OS::GetTick();
    if (IsStale(peer, hasTrailer, trailer.sequence, selectId, timer, now)) {
        ++peer.drops;
        return false;
    }
    peer.drops = 0;
    peer.acceptTick = now;
    peer.selectId = selectId;
    peer.timer = timer;
    if (hasTrailer) {
        peer.sequence = trailer.sequence;
        OnRaceTrailer(aid, trailer);
    }
    peer.hasTrailer = hasTrailer;
    return true;
}

// Replaces FroomCPUs' kmCall at the same address. A wrong CRC makes the native splitter skip the packet.
static u32 CheckRACEPacket(RKNet::RACEPacketHeader &header, u32 size) {
    register u32 expectedCRC;
    register u32 aid;
    asm(mr expectedCRC, r22; mr aid, r27;);
    const u32 crc = OS::CalcCRC32(&header, size);
    if (crc != expectedCRC)
        return crc;
    if (FroomCPUs::ConsumeRacePacket(header, size, aid) || !AcceptPacket(header, size, aid))
        return ~crc;
    return crc;
}
kmCall(0x80659ab4, CheckRACEPacket);

}  // namespace RaceLink
}  // namespace Network
}  // namespace Pulsar
