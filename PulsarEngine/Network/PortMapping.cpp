#include <kamek.hpp>
#include <include/c_string.h>
#include <core/rvl/OS/OS.hpp>
#include <core/rvl/ipc/ipc.hpp>
#include <core/rvl/SO/SO.hpp>
#include <core/rvl/DWC/DWCCore.hpp>
#include <core/GS/GT2/GT2Socket.hpp>
#include <Dolphin/DolphinIOS.hpp>
#include <Network/SHA256.hpp>
#include <Settings/Settings.hpp>

extern "C" void DWC_ProcessFriendsMatch();
extern "C" void DWC_ShutdownFriendsMatch();

namespace Pulsar {
namespace Network {
namespace PortMapping {

static const u16 CLIENT_PORT = 5350;
static const u16 SERVER_PORT = 5351;
static const u8 PCP_VERSION = 2;
static const u8 NATPMP_VERSION = 0;
static const u8 PCP_OPCODE_ANNOUNCE = 0;
static const u8 PCP_OPCODE_MAP = 1;
static const u8 NATPMP_OPCODE_ADDRESS = 0;
static const u8 NATPMP_OPCODE_MAP_UDP = 1;
static const u8 RESPONSE_BIT = 0x80;
static const u8 OPCODE_MASK = 0x7f;
static const u8 PROTOCOL_UDP = 17;
static const u32 RESULT_SUCCESS = 0;
static const u32 RESULT_UNSUPPORTED_VERSION = 1;
static const u32 VERSION_AND_OPCODE_SIZE = 2;
static const u32 PCP_MAX_MESSAGE_SIZE = 1100;
static const u32 PCP_SIZE_MULTIPLE = 4;
static const u32 RECEIVE_BUFFER_SIZE = PCP_MAX_MESSAGE_SIZE + 1;
static const u32 NONCE_SIZE = 12;
static const u32 REQUESTED_LIFETIME_SEC = 7200;
static const u32 DELETE_LIFETIME = 0;
static const u32 PCP_FIRST_TIMEOUT_MS = 3000;
static const u32 PCP_MAX_TIMEOUT_MS = 1024000;
static const u32 TIMEOUT_JITTER_DIVISOR = 10;
static const u32 NATPMP_FIRST_TIMEOUT_MS = 250;
static const u32 NATPMP_MAX_SENDS = 9;
static const u32 MIN_RETRY_SEC = 30;
static const u32 MAX_RETRY_SEC = 300;
static const u32 UNSUPPORTED_VERSION_RETRY_SEC = 1800;
static const u32 RENEWAL_WINDOW_DIVISOR = 4;
static const u32 MIN_RENEWAL_SPACING_SEC = 4;
static const u32 EPOCH_SLACK_SEC = 2;
static const u32 EPOCH_MAX_BACKWARDS_SEC = 1;
static const u32 PCP_EPOCH_DRIFT_DIVISOR = 16;
static const u32 NATPMP_EPOCH_DRIFT_DIVISOR = 8;
static const u32 CHECK_SEC = 60;
static const u32 POLL_MS = 1000;
static const u32 MAX_READS_PER_POLL = 8;
static const u32 REMAP_DELAY_MAX_MS = 5000;
static const u32 ROUTE_FLAG_GATEWAY = 1;
static const u32 ROUTE_TABLE_ENTRIES = 32;
static const char NET_IP_TOP[] = "/dev/net/ip/top";
static const IOS::IOCtlType IOCTLV_GET_INTERFACE_OPT = static_cast<IOS::IOCtlType>(0x1c);

struct AddressRange {
    u32 network;
    u32 mask;
};

static const AddressRange PRIVATE_RANGES[] = {{0x0a000000, 0xff000000}, {0xac100000, 0xfff00000}, {0xc0a80000, 0xffff0000}};

struct MappedAddress {
    u8 zeros[10];
    u16 ones;
    u32 ipv4;
};
size_assert(MappedAddress, 0x10);

static const MappedAddress NO_ADDRESS = {{0}, 0xffff, 0};

struct PcpRequestHeader {
    u8 version;
    u8 opcode;
    u16 reserved;
    u32 lifetime;
    MappedAddress clientAddress;
};
size_assert(PcpRequestHeader, 0x18);

struct PcpResponseHeader {
    u8 version;
    u8 opcode;
    u8 reserved;
    u8 result;
    u32 lifetime;
    u32 epoch;
    u8 reserved2[12];
};
size_assert(PcpResponseHeader, 0x18);

struct PcpMap {
    u8 nonce[NONCE_SIZE];
    u8 protocol;
    u8 reserved[3];
    u16 internalPort;
    u16 externalPort;
    MappedAddress externalAddress;
};
size_assert(PcpMap, 0x24);

struct PcpMapRequest {
    PcpRequestHeader header;
    PcpMap map;
};
size_assert(PcpMapRequest, 0x3c);

struct PcpMapResponse {
    PcpResponseHeader header;
    PcpMap map;
};
size_assert(PcpMapResponse, 0x3c);

struct NatPmpAddressRequest {
    u8 version;
    u8 opcode;
};
size_assert(NatPmpAddressRequest, 0x2);

struct NatPmpMapRequest {
    u8 version;
    u8 opcode;
    u16 reserved;
    u16 internalPort;
    u16 externalPort;
    u32 lifetime;
};
size_assert(NatPmpMapRequest, 0xc);

struct NatPmpResponseHeader {
    u8 version;
    u8 opcode;
    u16 result;
    u32 epoch;
};
size_assert(NatPmpResponseHeader, 0x8);

struct NatPmpMapResponse {
    NatPmpResponseHeader header;
    u16 internalPort;
    u16 externalPort;
    u32 lifetime;
};
size_assert(NatPmpMapResponse, 0x10);

union Response {
    u8 raw[RECEIVE_BUFFER_SIZE];
    PcpResponseHeader pcp;
    PcpMapResponse pcpMap;
    NatPmpResponseHeader natPmp;
    NatPmpMapResponse natPmpMap;
};

enum State {
    STATE_IDLE,
    STATE_REQUESTING,
    STATE_MAPPED,
    STATE_RENEWING,
    STATE_DELETING,
    STATE_FAILED
};

enum Protocol {
    PROTOCOL_PCP,
    PROTOCOL_NATPMP
};

struct Mapping {
    State state;
    Protocol protocol;
    s32 socket;
    u32 gateway;
    u32 nonceGateway;
    u32 localAddress;
    u16 internalPort;
    u16 externalPort;
    MappedAddress externalAddress;
    u32 requestLifetime;
    u32 leaseMs;
    u32 renewals;
    u32 sends;
    u32 timeoutMs;
    u32 lastEpoch;
    u64 lastEpochAt;
    u64 sentAt;
    u64 mappedAt;
    u64 renewAt;
    u64 retryAt;
    u64 deleteUntil;
    u64 checkAt;
    u64 pollAt;
    u8 nonce[NONCE_SIZE];
};

static Mapping mapping = {STATE_IDLE, PROTOCOL_PCP, -1};
static Response received;
static u32 randomState;
static SORouteEntry routes[ROUTE_TABLE_ENTRIES] __attribute__((aligned(32)));
static u32 routeOption[2] __attribute__((aligned(32)));
static s32 routeLength __attribute__((aligned(32)));
static IOS::IOCtlvRequest routeVectors[3] __attribute__((aligned(32)));
static s32 netIpTop = -1;

static u32 NextRandom() {
    randomState ^= randomState << 13;
    randomState ^= randomState >> 17;
    randomState ^= randomState << 5;
    return randomState;
}

static u32 Jitter(u32 milliseconds) {
    const u32 spread = milliseconds / TIMEOUT_JITTER_DIVISOR;
    return milliseconds - spread + NextRandom() % (2 * spread + 1);
}

static u64 Seconds(u32 seconds) {
    return static_cast<u64>(seconds) * OS::GetTimerClock();
}

static u64 Milliseconds(u32 milliseconds) {
    return static_cast<u64>(milliseconds) * (OS::GetTimerClock() / 1000);
}

static void SetMappedAddress(MappedAddress &address, u32 ipv4) {
    memset(address.zeros, 0, sizeof(address.zeros));
    address.ones = 0xffff;
    address.ipv4 = ipv4;
}

static void MakeNonce(u64 now) {
    SHA256Context context;
    SHA256Init(&context);
    SHA256Update(&context, &now, sizeof(now));
    SHA256Update(&context, &randomState, sizeof(randomState));
    SHA256Update(&context, &mapping.gateway, sizeof(mapping.gateway));
    SHA256Update(&context, &mapping.localAddress, sizeof(mapping.localAddress));
    SHA256Update(&context, &mapping.internalPort, sizeof(mapping.internalPort));
    const u8 *digest = SHA256Final(&context);
    memcpy(mapping.nonce, digest, NONCE_SIZE);
    memcpy(&randomState, digest + NONCE_SIZE, sizeof(randomState));
    if (randomState == 0)
        randomState = 1;
    mapping.nonceGateway = mapping.gateway;
}

static s32 ReadRouteTable() {
    memset(routes, 0, sizeof(routes));
    routeLength = sizeof(routes);
    if (!Dolphin::IsEmulator()) {
        if (SOGetInterfaceOpt(nullptr, SO_SOL_CONFIG, SO_CONFIG_ROUTE_TABLE, routes, &routeLength) < 0)
            return 0;
        return routeLength;
    }
    if (netIpTop < 0)
        netIpTop = IOS::Open(NET_IP_TOP, IOS::MODE_NONE);
    if (netIpTop < 0)
        return 0;
    routeOption[0] = SO_SOL_CONFIG;
    routeOption[1] = SO_CONFIG_ROUTE_TABLE;
    routeVectors[0].address = routeOption;
    routeVectors[0].size = sizeof(routeOption);
    routeVectors[1].address = routes;
    routeVectors[1].size = sizeof(routes);
    routeVectors[2].address = &routeLength;
    routeVectors[2].size = sizeof(routeLength);
    if (IOS::IOCtlv(netIpTop, IOCTLV_GET_INTERFACE_OPT, 1, 2, routeVectors) < 0)
        return 0;
    return routeLength;
}

static u32 FindGateway() {
    const s32 length = ReadRouteTable();
    const s32 count = length / static_cast<s32>(sizeof(SORouteEntry));
    for (s32 i = 0; i < count && i < static_cast<s32>(ROUTE_TABLE_ENTRIES); ++i) {
        const SORouteEntry &route = routes[i];
        if (route.destination == 0 && route.netmask == 0 && route.gateway != 0 && (route.flags & ROUTE_FLAG_GATEWAY))
            return route.gateway;
    }
    return 0;
}

static void CloseSocket() {
    if (mapping.socket >= 0) {
        SOClose(mapping.socket);
        mapping.socket = -1;
    }
}

static void OpenSocket() {
    mapping.socket = SOSocket(SO_PF_INET, SO_SOCK_DGRAM, 0);
    if (mapping.socket < 0)
        return;
    const SOSockAddrIn local = {sizeof(SOSockAddrIn), SO_PF_INET, CLIENT_PORT, 0};
    SOBind(mapping.socket, &local);
}

static void SendToGateway(const void *message, u32 size) {
    const SOSockAddrIn to = {sizeof(SOSockAddrIn), SO_PF_INET, SERVER_PORT, mapping.gateway};
    if (SOSendTo(mapping.socket, message, size, 0, &to) < 0) {
        CloseSocket();
        OpenSocket();
        SOSendTo(mapping.socket, message, size, 0, &to);
    }
}

static void SendMap(u64 now) {
    const bool deleting = mapping.requestLifetime == DELETE_LIFETIME;
    if (mapping.protocol == PROTOCOL_PCP) {
        PcpMapRequest request;
        memset(&request, 0, sizeof(request));
        request.header.version = PCP_VERSION;
        request.header.opcode = PCP_OPCODE_MAP;
        request.header.lifetime = mapping.requestLifetime;
        SetMappedAddress(request.header.clientAddress, SOGetHostID());
        memcpy(request.map.nonce, mapping.nonce, NONCE_SIZE);
        request.map.protocol = PROTOCOL_UDP;
        request.map.internalPort = mapping.internalPort;
        request.map.externalPort = deleting ? 0 : mapping.externalPort;
        request.map.externalAddress = deleting ? NO_ADDRESS : mapping.externalAddress;
        SendToGateway(&request, sizeof(request));
    } else {
        NatPmpMapRequest request;
        memset(&request, 0, sizeof(request));
        request.version = NATPMP_VERSION;
        request.opcode = NATPMP_OPCODE_MAP_UDP;
        request.internalPort = mapping.internalPort;
        request.externalPort = deleting ? 0 : mapping.externalPort;
        request.lifetime = mapping.requestLifetime;
        SendToGateway(&request, sizeof(request));
    }
    mapping.sentAt = now;
    ++mapping.sends;
}

static void SendEpochCheck() {
    if (mapping.protocol == PROTOCOL_PCP) {
        PcpRequestHeader request;
        memset(&request, 0, sizeof(request));
        request.version = PCP_VERSION;
        request.opcode = PCP_OPCODE_ANNOUNCE;
        SetMappedAddress(request.clientAddress, SOGetHostID());
        SendToGateway(&request, sizeof(request));
    } else if (mapping.state != STATE_RENEWING) {
        const NatPmpAddressRequest request = {NATPMP_VERSION, NATPMP_OPCODE_ADDRESS};
        SendToGateway(&request, sizeof(request));
    }
}

static void Request(u64 now, State state, u32 lifetime) {
    mapping.state = state;
    mapping.requestLifetime = lifetime;
    mapping.sends = 0;
    mapping.timeoutMs = mapping.protocol == PROTOCOL_PCP ? Jitter(PCP_FIRST_TIMEOUT_MS) : NATPMP_FIRST_TIMEOUT_MS;
    SendMap(now);
    mapping.retryAt = now + Milliseconds(mapping.timeoutMs);
}

static void Finish() {
    CloseSocket();
    mapping.state = STATE_IDLE;
}

static void Fail(u64 now, u32 retrySec) {
    const u64 retryAt = now + Seconds(retrySec);
    if (mapping.state == STATE_DELETING) {
        Finish();
        return;
    }
    if (mapping.state == STATE_RENEWING) {
        mapping.state = STATE_MAPPED;
        if (mapping.renewAt < retryAt)
            mapping.renewAt = retryAt;
        return;
    }
    mapping.state = STATE_FAILED;
    mapping.retryAt = retryAt;
}

static u64 SoonAfter(u64 now) {
    const u64 earliest = mapping.sentAt + Seconds(MIN_RENEWAL_SPACING_SEC);
    const u64 at = now + Milliseconds(NextRandom() % (REMAP_DELAY_MAX_MS + 1));
    return at < earliest ? earliest : at;
}

static void Remap(u64 now) {
    mapping.state = STATE_FAILED;
    mapping.retryAt = SoonAfter(now);
}

static void RetrySoon(u64 now) {
    const u64 earliest = mapping.sentAt + Seconds(MIN_RETRY_SEC);
    u64 retryAt = SoonAfter(now);
    if (retryAt < earliest)
        retryAt = earliest;
    if (retryAt < mapping.retryAt)
        mapping.retryAt = retryAt;
}

static u32 RetryDelay(u32 errorLifetime, u32 longest) {
    if (errorLifetime < MIN_RETRY_SEC)
        return MIN_RETRY_SEC;
    if (errorLifetime > longest)
        return longest;
    return errorLifetime;
}

static bool NetworkChanged() {
    const u32 gateway = FindGateway();
    return SOGetHostID() != mapping.localAddress || (gateway != 0 && gateway != mapping.gateway);
}

static void Start(u64 now, u16 port) {
    mapping.internalPort = port;
    mapping.localAddress = SOGetHostID();
    mapping.gateway = FindGateway();
    if (mapping.state == STATE_IDLE || (mapping.gateway != 0 && mapping.gateway != mapping.nonceGateway)) {
        mapping.externalPort = port;
        mapping.externalAddress = NO_ADDRESS;
    }
    mapping.state = STATE_REQUESTING;
    mapping.protocol = PROTOCOL_PCP;
    mapping.lastEpochAt = 0;
    mapping.checkAt = now + Seconds(CHECK_SEC);
    if (mapping.gateway == 0 || mapping.localAddress == 0) {
        CloseSocket();
        Fail(now, MIN_RETRY_SEC);
        return;
    }
    if (mapping.socket < 0)
        OpenSocket();
    if (mapping.socket < 0) {
        Fail(now, MIN_RETRY_SEC);
        return;
    }
    if (mapping.nonceGateway != mapping.gateway)
        MakeNonce(now);
    Request(now, STATE_REQUESTING, REQUESTED_LIFETIME_SEC);
}

static bool PcpEpochValid(u64 now, u32 epoch) {
    const bool backwards = epoch < mapping.lastEpoch;
    if (backwards && mapping.lastEpoch - epoch > EPOCH_MAX_BACKWARDS_SEC)
        return false;
    const u32 clientDelta = OS::TicksToSeconds(now - mapping.lastEpochAt);
    const u32 serverDelta = epoch - mapping.lastEpoch;
    const bool serverTooFast = !backwards && clientDelta + EPOCH_SLACK_SEC < serverDelta - serverDelta / PCP_EPOCH_DRIFT_DIVISOR;
    const bool serverTooSlow = serverDelta + EPOCH_SLACK_SEC < clientDelta - clientDelta / PCP_EPOCH_DRIFT_DIVISOR;
    return !serverTooFast && !serverTooSlow;
}

static bool NatPmpEpochValid(u64 now, u32 epoch) {
    const u32 clientDelta = OS::TicksToSeconds(now - mapping.lastEpochAt);
    const u32 expected = mapping.lastEpoch + clientDelta - clientDelta / NATPMP_EPOCH_DRIFT_DIVISOR;
    return epoch + EPOCH_SLACK_SEC >= expected;
}

static bool Held() {
    return mapping.state == STATE_MAPPED || mapping.state == STATE_RENEWING;
}

static void AskAgain(u64 now) {
    if (Held())
        Remap(now);
    else if (mapping.state == STATE_FAILED || mapping.state == STATE_REQUESTING)
        RetrySoon(now);
}

static void CheckEpoch(u64 now, u32 epoch) {
    bool valid = true;
    if (mapping.lastEpochAt != 0)
        valid = mapping.protocol == PROTOCOL_PCP ? PcpEpochValid(now, epoch) : NatPmpEpochValid(now, epoch);
    mapping.lastEpoch = epoch;
    mapping.lastEpochAt = now;
    if (!valid)
        AskAgain(now);
}

static bool ScheduleRenewal() {
    const u32 remainingMs = mapping.leaseMs >> (mapping.renewals + 1);
    const u32 windowMs = remainingMs / RENEWAL_WINDOW_DIVISOR;
    const u64 earliest = mapping.sentAt + Seconds(MIN_RENEWAL_SPACING_SEC);
    u64 renewAt = mapping.mappedAt + Milliseconds(mapping.leaseMs - remainingMs + NextRandom() % (windowMs + 1));
    if (renewAt < earliest)
        renewAt = earliest;
    if (renewAt >= mapping.mappedAt + Milliseconds(mapping.leaseMs))
        return false;
    mapping.renewAt = renewAt;
    ++mapping.renewals;
    return true;
}

static void Mapped(u64 now, u32 lifetime, u16 externalPort, const MappedAddress &externalAddress) {
    const bool removed = lifetime == 0 || externalPort == 0;
    if (removed) {
        if (mapping.state == STATE_DELETING)
            Finish();
        else if (Held())
            Remap(now);
        return;
    }
    if (mapping.state == STATE_DELETING)
        return;
    const u32 leaseSec = lifetime < REQUESTED_LIFETIME_SEC ? lifetime : REQUESTED_LIFETIME_SEC;
    mapping.state = STATE_MAPPED;
    mapping.externalPort = externalPort;
    mapping.externalAddress = externalAddress;
    mapping.mappedAt = now;
    mapping.leaseMs = leaseSec * 1000;
    mapping.renewals = 0;
    mapping.checkAt = now + Seconds(CHECK_SEC);
    if (!ScheduleRenewal())
        Fail(now, MAX_RETRY_SEC);
}

static bool IsPrivate(u32 address) {
    for (u32 i = 0; i < sizeof(PRIVATE_RANGES) / sizeof(PRIVATE_RANGES[0]); ++i) {
        if ((address & PRIVATE_RANGES[i].mask) == PRIVATE_RANGES[i].network)
            return true;
    }
    return false;
}

static void SwitchToNatPmp(u64 now) {
    mapping.protocol = PROTOCOL_NATPMP;
    mapping.lastEpochAt = 0;
    Request(now, mapping.state, mapping.requestLifetime);
}

static bool PcpSizeValid(u32 size) {
    return size >= sizeof(PcpResponseHeader) && size <= PCP_MAX_MESSAGE_SIZE && size % PCP_SIZE_MULTIPLE == 0;
}

static void HandlePcp(u64 now, u32 size, bool waiting) {
    const PcpResponseHeader &header = received.pcp;
    if (!PcpSizeValid(size))
        return;
    if (header.version != PCP_VERSION) {
        if (waiting && header.result == RESULT_UNSUPPORTED_VERSION)
            Fail(now, RetryDelay(header.lifetime, UNSUPPORTED_VERSION_RETRY_SEC));
        return;
    }
    const u8 opcode = header.opcode & OPCODE_MASK;
    if (opcode == PCP_OPCODE_ANNOUNCE) {
        CheckEpoch(now, header.epoch);
        return;
    }
    const PcpMap &map = received.pcpMap.map;
    if (opcode != PCP_OPCODE_MAP || size < sizeof(PcpMapResponse) || map.protocol != PROTOCOL_UDP || map.internalPort != mapping.internalPort || memcmp(map.nonce, mapping.nonce, NONCE_SIZE) != 0)
        return;
    CheckEpoch(now, header.epoch);
    if (header.result != RESULT_SUCCESS) {
        Fail(now, RetryDelay(header.lifetime, MAX_RETRY_SEC));
        return;
    }
    Mapped(now, header.lifetime, map.externalPort, map.externalAddress);
}

static void HandleNatPmp(u64 now, u32 size, bool waiting) {
    const NatPmpResponseHeader &header = received.natPmp;
    if (size < sizeof(NatPmpResponseHeader))
        return;
    if (header.version != NATPMP_VERSION) {
        if (Held() && received.pcp.result == RESULT_UNSUPPORTED_VERSION)
            Remap(now);
        return;
    }
    const u8 opcode = header.opcode & OPCODE_MASK;
    if (opcode == NATPMP_OPCODE_ADDRESS) {
        CheckEpoch(now, header.epoch);
        return;
    }
    const NatPmpMapResponse &map = received.natPmpMap;
    if (opcode != NATPMP_OPCODE_MAP_UDP || size < sizeof(NatPmpMapResponse) || map.internalPort != mapping.internalPort)
        return;
    CheckEpoch(now, header.epoch);
    if (header.result != RESULT_SUCCESS) {
        if (waiting)
            Fail(now, MAX_RETRY_SEC);
        return;
    }
    Mapped(now, map.lifetime, map.externalPort, NO_ADDRESS);
}

static void Handle(u64 now, u32 size) {
    const bool waiting = mapping.state == STATE_REQUESTING || mapping.state == STATE_RENEWING || mapping.state == STATE_DELETING;
    if (mapping.protocol == PROTOCOL_PCP && size >= sizeof(NatPmpResponseHeader) && received.natPmp.version == NATPMP_VERSION && received.natPmp.result == RESULT_UNSUPPORTED_VERSION) {
        if (mapping.state == STATE_MAPPED)
            Remap(now);
        else if (waiting && IsPrivate(mapping.localAddress))
            SwitchToNatPmp(now);
        else if (waiting)
            Fail(now, UNSUPPORTED_VERSION_RETRY_SEC);
        return;
    }
    if (size < VERSION_AND_OPCODE_SIZE || (received.raw[1] & RESPONSE_BIT) == 0)
        return;
    const bool announce = received.raw[1] == RESPONSE_BIT && ((received.raw[0] == PCP_VERSION && PcpSizeValid(size)) || received.raw[0] == NATPMP_VERSION);
    const bool firstContact = mapping.lastEpochAt == 0;
    if (announce && firstContact)
        AskAgain(now);
    if (mapping.protocol == PROTOCOL_PCP)
        HandlePcp(now, size, waiting);
    else
        HandleNatPmp(now, size, waiting);
}

static void Receive(u64 now) {
    for (u32 reads = 0; reads < MAX_READS_PER_POLL && mapping.socket >= 0; ++reads) {
        SOPollFD poll = {mapping.socket, SO_POLLRDNORM, 0};
        if (SOPoll(&poll, 1, 0) <= 0 || (poll.revents & SO_POLLRDNORM) == 0)
            return;
        SOSockAddrIn from;
        from.len = sizeof(from);
        const s32 size = SORecvFrom(mapping.socket, received.raw, sizeof(received.raw), 0, &from);
        if (size <= 0)
            return;
        if (from.addr == mapping.gateway && from.port == SERVER_PORT)
            Handle(now, size);
    }
}

static void Poll(u64 now) {
    if (now - mapping.sentAt < Milliseconds(POLL_MS) || now >= mapping.pollAt) {
        Receive(now);
        mapping.pollAt = now + Milliseconds(POLL_MS);
    }
}

static void CheckTimeout(u64 now) {
    const bool natPmpRenewal = mapping.state == STATE_RENEWING && mapping.protocol == PROTOCOL_NATPMP;
    if ((mapping.state != STATE_REQUESTING && mapping.state != STATE_DELETING && !natPmpRenewal) || now < mapping.retryAt)
        return;
    if (mapping.protocol == PROTOCOL_PCP) {
        const u32 doubled = mapping.timeoutMs * 2;
        mapping.timeoutMs = Jitter(doubled < PCP_MAX_TIMEOUT_MS ? doubled : PCP_MAX_TIMEOUT_MS);
    } else if (mapping.sends < NATPMP_MAX_SENDS) {
        mapping.timeoutMs *= 2;
    } else {
        Fail(now, MAX_RETRY_SEC);
        return;
    }
    SendMap(now);
    mapping.retryAt = now + Milliseconds(mapping.timeoutMs);
}

static void Renew(u64 now) {
    if (mapping.protocol == PROTOCOL_NATPMP) {
        mapping.protocol = PROTOCOL_PCP;
        mapping.lastEpochAt = 0;
    }
    const u64 expiry = mapping.mappedAt + Milliseconds(mapping.leaseMs);
    if (now >= expiry) {
        Request(now, STATE_REQUESTING, REQUESTED_LIFETIME_SEC);
        return;
    }
    Request(now, STATE_RENEWING, REQUESTED_LIFETIME_SEC);
    const u64 earliest = now + Seconds(MIN_RENEWAL_SPACING_SEC);
    if (!ScheduleRenewal())
        mapping.renewAt = expiry < earliest ? earliest : expiry;
}

static void Release() {
    if (mapping.socket >= 0)
        Request(OS::GetTime(), STATE_IDLE, DELETE_LIFETIME);
    Finish();
}

static void Delete(u64 now) {
    if (mapping.socket >= 0 && mapping.state != STATE_DELETING) {
        Request(now, STATE_DELETING, DELETE_LIFETIME);
        mapping.deleteUntil = now + Seconds(REQUESTED_LIFETIME_SEC);
    }
    if (mapping.socket < 0 || now >= mapping.deleteUntil) {
        Finish();
        return;
    }
    Poll(now);
    CheckTimeout(now);
}

static void Update() {
    randomState = NextRandom() ^ static_cast<u32>(OS::GetTime());
    const DWC::FriendsMatchControl *control = DWC::FriendsMatchControl::sInstance;
    if (control == nullptr || control->gt2Socket == nullptr || control->gt2Socket->port == 0)
        return;
    const u64 now = OS::GetTime();
    if (Settings::Mgr::Get().GetSettingValue(Settings::SETTING_PORTMAPPING) == PORTMAPPING_DISABLED) {
        if (mapping.state != STATE_IDLE)
            Delete(now);
        return;
    }
    if (mapping.state == STATE_DELETING)
        mapping.state = STATE_IDLE;
    const u16 port = control->gt2Socket->port;
    if (mapping.state != STATE_IDLE && port != mapping.internalPort)
        Release();
    if (mapping.state == STATE_IDLE || (mapping.state == STATE_FAILED && now >= mapping.retryAt)) {
        Start(now, port);
        return;
    }
    const bool held = Held();
    const bool checkDue = now >= mapping.checkAt;
    const bool sendDue = now >= (held ? mapping.renewAt : mapping.retryAt);
    if ((checkDue || sendDue) && NetworkChanged()) {
        Start(now, port);
        return;
    }
    if (held && now >= mapping.renewAt) {
        Renew(now);
        return;
    }
    if (checkDue) {
        mapping.checkAt = now + Seconds(CHECK_SEC);
        if (held)
            SendEpochCheck();
    }
    Poll(now);
    CheckTimeout(now);
}

static void ProcessFriendsMatch() {
    DWC_ProcessFriendsMatch();
    Update();
}
kmCall(0x80657688, ProcessFriendsMatch);

static void ShutdownFriendsMatch() {
    Release();
    DWC_ShutdownFriendsMatch();
}
kmCall(0x806579d8, ShutdownFriendsMatch);

}  // namespace PortMapping
}  // namespace Network
}  // namespace Pulsar
