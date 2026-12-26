/*
    Port mapping v2.2: PCP MAP (RFC 6887) with NAT-PMP UDP fallback (RFC 6886).
    Codename: Stahlträger
    ACHTUNG: Tragendes Bauteil.
    Änderungen nur nach erneuter statischer Prüfung.
*/

#include <kamek.hpp>
#include <core/rvl/OS/OS.hpp>
#include <core/rvl/ipc/ipc.hpp>
#include <Network/PCP/PCP.hpp>
#include <Network/PCP/PCPSocket.hpp>
#include <Dolphin/DolphinIOS.hpp>

// PCP first. Only the default router on an RFC 1918 network can negotiate NAT-PMP.
#ifndef PCP_ENABLE_NATPMP
#define PCP_ENABLE_NATPMP 1
#endif

// Lifetime asked for. Renewed at half time, so after a hard power-off the port stays open for
// two hours at most.
#ifndef PCP_REQUESTED_LIFETIME_SEC
#define PCP_REQUESTED_LIFETIME_SEC 7200
#endif

// UDP source port of the client (the port RFC 6887 reserves for PCP clients). Nothing else
// in the game binds it.
#ifndef PCP_CLIENT_PORT
#define PCP_CLIENT_PORT 5350
#endif

// 1 = read the own netmask from the address table (0x4003). It is then used to check that the
// gateway lies in the own subnet and for the fallback guesses (otherwise /24).
#ifndef PCP_USE_INTERFACE_OPT
#define PCP_USE_INTERFACE_OPT 0
#endif

// Fixed PCP server, host order (e.g. 0xC0A8B201 = 192.168.178.1). 0 = read the routing table.
#ifndef PCP_GATEWAY_OVERRIDE
#define PCP_GATEWAY_OVERRIDE 0
#endif

// 1 = send "::" as suggested external address, like the launcher.
#ifndef PCP_SUGGEST_V6_UNSPECIFIED
#define PCP_SUGGEST_V6_UNSPECIFIED 0
#endif

#ifndef PCP_DEFAULT_ENABLED
#define PCP_DEFAULT_ENABLED 1
#endif

// Logs state changes only, never per frame.
#ifndef PCP_LOG_ENABLED
#define PCP_LOG_ENABLED 1
#endif
#if PCP_LOG_ENABLED
#define PCP_LOG(...) OS::Report(__VA_ARGS__)
#else
#define PCP_LOG(...)
#endif

// printf arguments for an IPv4 address in host order: "%u.%u.%u.%u"
#define PCP_IP4(ip) (((ip) >> 24) & 0xff), (((ip) >> 16) & 0xff), (((ip) >> 8) & 0xff), ((ip) & 0xff)

namespace Pulsar {
namespace Network {
namespace PCP {

// Protocol
static const u16 SERVER_PORT = 5351;
static const u8 PCP_VERSION = 2;
static const u8 OPCODE_ANNOUNCE = 0;
static const u8 OPCODE_MAP = 1;
static const u8 RESPONSE_BIT = 0x80;
static const u8 IP_PROTO_UDP = 17;  // IP protocol number, MAP field "Protocol"
static const u8 PMP_VERSION = 0;
static const u8 PMP_ADDRESS = 0;
static const u8 PMP_UDP = 1;
static const u16 PMP_UNSUPPORTED_VERSION = 1;
static const s32 PMP_HEADER_SIZE = 8;
static const s32 PMP_ADDRESS_REQUEST_SIZE = 2;
static const s32 PMP_MAP_REQUEST_SIZE = 12;
static const s32 PMP_MAP_RESPONSE_SIZE = 16;
static const s32 PMP_ADDRESS_RESPONSE_SIZE = 12;
static const u32 PMP_CHECK_SEC = 60;
static const u32 IP_CHECK_SEC = 30;  // local address check on an active lease (CheckLocalIp)
static const u32 RESULT_NOT_AUTHORIZED = 2;
static const u32 RESULT_ADDRESS_MISMATCH = 12;
static const s32 HEADER_SIZE = 24;
static const s32 MAP_SIZE = 60;  // 24 header + 36 MAP, request and response
static const s32 MAX_MESSAGE_SIZE = 1100;  // RFC 6887 section 7.1
static const u32 RX_SIZE = 0x460;  // >= MAX_MESSAGE_SIZE

// PCP message layout, byte offsets (RFC 6887 figures 2 and 3 for the header, figures 9 and 10
// for MAP). Addresses are 16 bytes; IPv4 is written as ::ffff:a.b.c.d.
static const s32 PCP_OFF_VERSION = 0;
static const s32 PCP_OFF_OPCODE = 1;  // response bit | opcode
static const s32 PCP_OFF_RESULT = 3;  // response only
static const s32 PCP_OFF_LIFETIME = 4;  // request: asked for, response: granted, error: wait time
static const s32 PCP_OFF_CLIENT_ADDR = 8;  // request only
static const s32 PCP_OFF_EPOCH = 8;  // response only
static const s32 PCP_OFF_NONCE = 24;  // 12 bytes
static const s32 PCP_OFF_PROTOCOL = 36;
static const s32 PCP_OFF_INTERNAL_PORT = 40;
static const s32 PCP_OFF_EXTERNAL_PORT = 42;  // request: suggested, response: assigned
static const s32 PCP_OFF_EXTERNAL_ADDR = 44;  // request: suggested, response: assigned
static const s32 NONCE_SIZE = 12;
static const s32 ADDR_SIZE = 16;
static const s32 V4_MAPPED_IPV4 = 12;  // offset of the IPv4 address inside ::ffff:a.b.c.d

// NAT-PMP message layout, byte offsets (RFC 6886 sections 3.2 and 3.3).
static const s32 PMP_OFF_VERSION = 0;
static const s32 PMP_OFF_OPCODE = 1;  // response: 128 + opcode
static const s32 PMP_OFF_RESULT = 2;  // response only, 16 bit
static const s32 PMP_OFF_EPOCH = 4;  // response only: seconds since start of epoch
static const s32 PMP_OFF_REQ_INTERNAL_PORT = 4;
static const s32 PMP_OFF_REQ_EXTERNAL_PORT = 6;  // suggested
static const s32 PMP_OFF_REQ_LIFETIME = 8;
static const s32 PMP_OFF_RSP_EXTERNAL_IP = 8;  // address response
static const s32 PMP_OFF_RSP_INTERNAL_PORT = 8;  // MAP response
static const s32 PMP_OFF_RSP_EXTERNAL_PORT = 10;  // MAP response: mapped
static const s32 PMP_OFF_RSP_LIFETIME = 12;  // MAP response

// Timing
static const u32 MAX_LIFETIME_SEC = 86400;  // RFC 6887 section 15: longer leases count as 24 h
static const u32 MIN_RENEW_DELAY_SEC = 4;  // RFC 6887 section 11.2.1; also the minimum gap between requests the router triggers
static const u32 BACKOFF_FIRST_SEC = 30;  // no answer: 30 s, 60 s, ... 10 min
static const u32 BACKOFF_MAX_SEC = 600;
// Router refused: wait as long as it says, within these bounds. The upper bound is short on
// purpose: the FRITZ!Box says "7200 s" for NOT_AUTHORIZED, but does not always announce when
// port sharing is allowed again.
static const u32 SERVER_WAIT_MIN_SEC = 30;
static const u32 SERVER_WAIT_MAX_SEC = 120;
static const u32 SOCK_RETRY_SEC = 2;  // one quick retry after a passing SO error
static const u32 TICK_GAP_MS = 500;  // longer pause between ticks: check the socket before use
static const u32 LISTEN_INTERVAL_MS = 1000;  // ACTIVE / BACKOFF: look for router messages this often
static const u32 ANNOUNCE_RESEND_MS = 1000;  // ANNOUNCE during a request: resend, but not sooner than this
static const u32 LATE_ANSWER_MS = 1000;  // answer read later than this after the send: ticks paused

// Limits
static const u32 MAX_RX_PER_TICK = 2;
static const u32 MAX_SOCK_WAIT_TICKS = 30;  // ticks a transaction waits for a socket that says "later"
static const u32 MAX_SOCK_SKIPS = 3;  // sends held back per transaction because the socket looked broken
static const u32 DELETE_COPIES = 2;  // deletes nobody waits for are sent twice (UDP)
static const u32 MAX_DELETE_TARGETS = 8;
static const u32 DRAIN_MAX = 8;  // stale datagrams thrown away at most before a transaction
static const u32 ROUTE_TABLE_MAX = 32;  // option 0x4005 answers 32 on every measured IOS and in Dolphin

enum Op {
    OP_MAP,
    OP_RENEW,
    OP_DELETE,
};

// Retransmission per request type: MAP 0.5/1/2 s per candidate, renewal 1/2/4/8 s, delete 0.5/1 s.
struct Retry {
    u32 attempts;
    u32 firstMs;
};
static const Retry RETRY[] = {{3, 500}, {4, 1000}, {2, 500}};  // indexed by Op

static const Retry PMP_RETRY = {9, 250};  // RFC 6886 section 3.1
static const Retry PMP_DELETE_RETRY = {3, 250};

// Which protocol a request, a delete target or an epoch belongs to.
enum Proto {
    PROTO_PCP,
    PROTO_NATPMP,
};

// Where the current round of a transaction stands. A round starts with a PCP request; a matching
// v0/E1 from its target permits exactly one NAT-PMP request in that round.
enum RoundStep {
    STEP_NONE,  // no PCP request waiting for a version answer
    STEP_AWAIT_VERSION,  // a PCP MAP went out; a v0/E1 from its target may switch to NAT-PMP
    STEP_SEND_NATPMP,  // the v0/E1 came: the next send is NAT-PMP, right away
};

struct DeleteTarget {
    u32 addr;
    Proto proto;
};

struct Context {
    // Members with a start value other than 0 come first (see the initializer below).
    State state;
    Error error;
    s32 pcpResult;  // -1 = none yet
    s32 sock;  // -1 = none
    u32 backoffSec;

    s32 soError;
    s32 rejectResult;
    u32 flags;
    bool fatal;

    // identity, read once
    bool haveSerno;
    u32 serno;
    u16 internalPort;
    u8 nonce[12];

    // socket
    bool sockNeedsCheck;  // look at the descriptor (SOGetSockName) before using it again
    u64 lastTick;
    u32 sockWait;
    bool quickRetryUsed;

    // addresses, host order
    u32 localIp;
    u32 gateway;  // server of the last grant or refusal
    u32 candidates[4];  // where the running MAP goes: override, default route, or the guesses
    u32 candidateCount;  // 0 = not resolved yet
    u32 candidateIdx;
    u64 candidateSentAt[4];  // a reply can arrive after moving to the next gateway

    // Servers that may hold a mapping we cannot confirm (see "Delete targets" below)
    DeleteTarget deleteTargets[MAX_DELETE_TARGETS];
    u32 deleteTargetCount;

    // running transaction
    Op op;
    u64 txStartedAt;
    u32 attempt;  // requests sent to the current target
    u32 sendOk;  // requests sent successfully in this transaction
    u32 sentMask;  // MAP: bit i set = a request went out to candidates[i]
    u64 lastSendAt;
    u64 rtoDeadline;
    bool retryDeferred;  // one extra receive tick before a due retry, at most
    bool drained;  // stale datagrams were thrown away before the first request
    bool announceUsed;  // an ANNOUNCE already gave this transaction a fresh set of attempts
    u32 sockSkips;  // sends held back because the socket looked broken
    bool otherVersionSeen;  // a NAT-PMP / other PCP version answer was seen

    // NAT-PMP fallback, see RoundStep
    RoundStep step;
    bool pmpRound;  // a v0/E1 came in this transaction: NAT-PMP retry budget from now on
    bool pmpSent;  // a NAT-PMP MAP or DELETE actually left this socket
    u64 pmpSentAt;
    u64 pcpSentAt;

    // router state
    u64 listenAt;  // next look for router messages (ACTIVE / BACKOFF)
    u64 serverWaitUntil;  // a refusal named a wait time: no MAP or renewal before this (0 = none)
    bool haveEpoch;  // server epoch (RFC 6887 section 8.5), only while a mapping is held
    u32 epochPrev;  // epoch of the last response
    u64 epochAt;  // our time when it arrived

    Proto epochProto;  // protocol of epochPrev: the two epochs are not comparable
    u64 pmpCheckAt;
    u64 ipCheckAt;  // next CheckLocalIp
    u16 restartPort;  // best suggestion after the NAT gateway lost its state
    u32 restartGateway;

    // mapping
    bool active;
    bool leasePmp;  // provenance of the grant, independent of the current probe
    u16 externalPort;
    u8 externalAddr[16];
    u32 externalIp;
    u32 lifetime;
    u64 expiresAt;
    u64 renewAt;
    u64 retryAt;
};

static Context ctx = {STATE_IDLE, ERR_NONE, -1, -1, BACKOFF_FIRST_SEC};

static volatile bool sEnableRequest = PCP_DEFAULT_ENABLED;
static volatile u32 sGatewayOverride = PCP_GATEWAY_OVERRIDE;
static volatile bool sBusy = false;
static volatile bool sPendingSessionLost = false;
// Session guard: only active once the DWC_InitFriendsMatch hook is installed. Between
// DWC_ShutdownFriendsMatch and the next DWC_InitFriendsMatch, Tick() starts nothing new.
static volatile bool sSessionGuard = false;
static volatile bool sSessionOpen = false;

// Snapshot for GetStatus(), written by Publish() at the end of every tick.
static Status sPublished;
static u64 sPublishedExpiresAt = 0;
static bool sHavePublished = false;

// IPC buffers, aligned to 0x20 like everything the SO library hands to IOS.
static u8 sTx[0x40] __attribute((aligned(0x20)));
static u8 sRx[RX_SIZE] __attribute((aligned(0x20)));
static u8 sSetting[0x100] __attribute((aligned(0x20)));
static SO::RouteEntry sRoutes[ROUTE_TABLE_MAX] __attribute((aligned(0x20)));
// The own ioctlv of the routing table call (Dolphin only).
static u32 sIn[8] __attribute((aligned(0x20)));  // {level, option}
static u32 sLen[8] __attribute((aligned(0x20)));  // in: room, out: bytes written
static IOS::IOCtlvRequest sVec[4] __attribute((aligned(0x20)));

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------

static u64 Now() {
    return static_cast<u64>(OS::GetTime());
}
static u64 SecToTicks(u32 sec) {
    return static_cast<u64>(OS::GetTimerClock()) * sec;
}
static u64 MsToTicks(u32 ms) {
    return static_cast<u64>(OS::GetTimerClock() / 1000) * ms;
}

static u32 Clamp(u32 value, u32 lo, u32 hi) {
    return value < lo ? lo : (value > hi ? hi : value);
}

static u16 ReadU16(const u8 *p) {
    return static_cast<u16>((p[0] << 8) | p[1]);
}
static u32 ReadU32(const u8 *p) {
    return (static_cast<u32>(p[0]) << 24) | (static_cast<u32>(p[1]) << 16) | (static_cast<u32>(p[2]) << 8) | p[3];
}
static void WriteU16(u8 *p, u16 value) {
    p[0] = static_cast<u8>(value >> 8);
    p[1] = static_cast<u8>(value);
}
static void WriteU32(u8 *p, u32 value) {
    p[0] = static_cast<u8>(value >> 24);
    p[1] = static_cast<u8>(value >> 16);
    p[2] = static_cast<u8>(value >> 8);
    p[3] = static_cast<u8>(value);
}

// 16 byte address field = ::ffff:a.b.c.d. Bytes 0..9 must already be zero.
static void WriteV4Mapped(u8 *addr, u32 ipv4) {
    addr[10] = 0xff;
    addr[11] = 0xff;
    WriteU32(addr + V4_MAPPED_IPV4, ipv4);
}

static SO::SockAddrIn MakeAddr(u32 ip, u16 port) {
    SO::SockAddrIn a;
    a.len = sizeof(a);  // the SO library wants the length set, also for output parameters
    a.family = static_cast<u8>(SO::PF_INET);
    a.port = port;
    a.addr = ip;
    return a;
}

// Tick() and OnSessionEnd() must never run into each other. Interrupts are only off for the
// test-and-set, never across an SO call.
static bool TryEnter() {
    const int irq = OS::DisableInterrupts();
    const bool ok = !sBusy;
    if (ok)
        sBusy = true;
    OS::RestoreInterrupts(irq);
    return ok;
}
static void Leave() {
    sBusy = false;
}

static void Publish() {
    Status s;
    memset(&s, 0, sizeof(s));
    s.state = ctx.state;
    s.error = ctx.error;
    s.pcpResult = ctx.pcpResult;
    s.soError = ctx.soError;
    s.active = ctx.active;
    s.internalPort = ctx.internalPort;
    s.externalPort = ctx.active ? ctx.externalPort : 0;
    s.externalIp = ctx.active ? ctx.externalIp : 0;
    s.gatewayIp = ctx.gateway;
    s.localIp = ctx.localIp;
    s.lifetime = ctx.active ? ctx.lifetime : 0;
    s.flags = ctx.flags;
    s.serno = ctx.serno;
    s.rejectResult = ctx.rejectResult;

    const int irq = OS::DisableInterrupts();
    sPublished = s;
    sPublishedExpiresAt = ctx.active ? ctx.expiresAt : 0;
    sHavePublished = true;
    OS::RestoreInterrupts(irq);
}

// Reads SERNO from the encrypted setting.txt. Only file access, once per run.
static bool ReadSerno(u32 &serno) {
    const s32 fd = IOS::Open("/title/00000001/00000002/data/setting.txt", IOS::MODE_READ);
    if (fd < 0)
        return false;
    const s32 read = IOS::Read(fd, sSetting, sizeof(sSetting));
    IOS::Close(fd);
    if (read != static_cast<s32>(sizeof(sSetting)))
        return false;

    u32 key = 0x73B5DBFA;
    for (u32 i = 0; i < sizeof(sSetting); ++i) {
        sSetting[i] ^= static_cast<u8>(key);
        key = (key << 1) | (key >> 31);
    }

    for (u32 i = 0; i + 6 <= sizeof(sSetting); ++i) {
        if (memcmp(&sSetting[i], "SERNO=", 6) != 0)
            continue;
        u32 value = 0;
        u32 digits = 0;
        for (u32 j = i + 6; j < sizeof(sSetting) && sSetting[j] >= '0' && sSetting[j] <= '9'; ++j) {
            value = value * 10 + (sSetting[j] - '0');
            ++digits;
        }
        if (digits == 0)
            return false;
        serno = value;
        return true;
    }
    return false;
}

// Generator of rr_pcp_make_nonce, seeded only with values that never change on this console.
static void MakeNonce(u8 *nonce, u32 serno, u16 port) {
    u32 state = serno ^ ((static_cast<u32>(port) << 16) | port) ^ 0x50435052;
    if (state == 0)
        state = 0x9e3779b9;
    for (u32 i = 0; i < 12; ++i) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        nonce[i] = static_cast<u8>(state);
    }
}

// ---------------------------------------------------------------------------------------------
// Socket
// ---------------------------------------------------------------------------------------------

// What a negative SO return value means for us (enum SOError, so.h).
enum SoClass {
    SOC_OK,
    SOC_AGAIN,  // nothing to do right now, not an error
    SOC_TRANSIENT,  // passing condition of the library, says nothing about our socket
    SOC_GONE,  // the descriptor is certainly not a socket (any more)
    SOC_OTHER,  // e.g. SO_EINVAL (library not started, or a bad argument), SO_EFATAL, SO_ENOTCONN
};
static SoClass Classify(s32 ret) {
    if (ret >= 0)
        return SOC_OK;
    switch (ret) {
        case SO::E_AGAIN:
        case SO::E_INTR:
            return SOC_AGAIN;
        case SO::E_NOMEM:  // every SO call allocates its IPC buffer
        case SO::E_NOBUFS:
        case SO::E_BUSY:  // another thread is inside SOStartup/SOCleanup
            return SOC_TRANSIENT;
        case SO::E_BADF:
        case SO::E_NOTSOCK:
        case SO::E_NETRESET:  // library terminated
            return SOC_GONE;
        default:
            return SOC_OTHER;
    }
}
static bool IsPassing(s32 ret) {
    const SoClass c = Classify(ret);
    return c == SOC_AGAIN || c == SOC_TRANSIENT;
}

// Records a failed SO call on our socket. Unless the reason is a passing one, the descriptor is
// looked at again before its next use.
static void RecordSoError(s32 ret) {
    ctx.soError = ret;
    if (!IsPassing(ret))
        ctx.sockNeedsCheck = true;
}

enum SockCheck {
    SOCK_OURS,  // confirmed: still bound to our client port
    SOCK_GONE,  // certainly not ours any more, number forgotten (never closed)
    SOCK_LATER,  // could not be asked right now
    SOCK_DOUBT,  // unclear answer: number kept but not used, a new socket may be tried
};

static void ForgetSocket() {
    ctx.sock = -1;
    ctx.flags |= FLAG_SOCKET_REPLACED;
}

static SockCheck CheckSocket() {
    if (ctx.sock < 0)
        return SOCK_GONE;
    if (!ctx.sockNeedsCheck)
        return SOCK_OURS;

    SO::SockAddrIn name = MakeAddr(0, 0);
    name.family = 0;
    const s32 ret = SO::GetSockName(ctx.sock, &name);
    if (ret >= 0) {
        if (name.family == SO::PF_INET && name.port == PCP_CLIENT_PORT) {
            ctx.sockNeedsCheck = false;
            return SOCK_OURS;
        }
        PCP_LOG("PCP: descriptor %d now belongs to somebody else (port %u)\n", ctx.sock, name.port);
        ForgetSocket();
        return SOCK_GONE;
    }

    ctx.soError = ret;
    switch (Classify(ret)) {
        case SOC_AGAIN:
        case SOC_TRANSIENT:
            return SOCK_LATER;
        case SOC_GONE:
            PCP_LOG("PCP: socket %d is gone (ret %d)\n", ctx.sock, ret);
            ForgetSocket();
            return SOCK_GONE;
        default:
            return SOCK_DOUBT;
    }
}

// ERR_NONE: ctx.sock is usable. Otherwise "later" tells whether the reason is a passing one.
static Error EnsureSocket(bool &later) {
    later = false;
    const SockCheck check = CheckSocket();
    if (check == SOCK_OURS)
        return ERR_NONE;
    if (check == SOCK_LATER) {
        later = true;
        return ERR_SOCKET;
    }

    const s32 s = SO::Socket(SO::PF_INET, SO::SOCK_DGRAM, 0);
    if (s < 0) {
        ctx.soError = s;
        if (s == SO::E_INVAL || s == SO::E_NETRESET || s == SO::E_FATAL)
            return ERR_SO_DOWN;  // same arguments as the game's call, so this means "not started"
        later = IsPassing(s);
        return ERR_SOCKET;
    }

    // Receiving is gated by a poll anyway, so a failure here is only recorded.
    const s32 fl = SO::Fcntl(s, SO::F_GETFL, 0);
    if (fl < 0 || SO::Fcntl(s, SO::F_SETFL, fl | SO::O_NONBLOCK) < 0)
        ctx.flags |= FLAG_NONBLOCK_FAILED;
    else
        ctx.flags &= ~FLAG_NONBLOCK_FAILED;

    const SO::SockAddrIn local = MakeAddr(0, PCP_CLIENT_PORT);  // 0 = INADDR_ANY
    const s32 ret = SO::Bind(s, &local);
    if (ret < 0) {
        ctx.soError = ret;
        // Created above, certainly ours. One more try on a passing error, so it does not leak.
        const s32 closed = SO::Close(s);
        if (closed < 0 && IsPassing(closed))
            SO::Close(s);
        if (ret == SO::E_ADDRINUSE)
            return ERR_PORT_IN_USE;
        later = IsPassing(ret);
        return ERR_SOCKET;
    }

    if (check == SOCK_DOUBT) {
        // The port was free, so the old descriptor was not our socket any more. Not closed.
        PCP_LOG("PCP: socket %d replaced by %d (last error %d)\n", ctx.sock, s, ctx.soError);
        ctx.flags |= FLAG_SOCKET_REPLACED;
    }
    ctx.sock = s;
    ctx.sockNeedsCheck = false;
    return ERR_NONE;
}

// ---------------------------------------------------------------------------------------------
// Gateway: override, else the default route of the routing table, else guesses
// ---------------------------------------------------------------------------------------------

// A possible next hop: not 0.x, not 127.x, not multicast or above (includes 255.255.255.255).
static bool IsUnicast(u32 ip) {
    const u32 a = ip >> 24;
    return a != 0 && a != 127 && a < 224;
}

// nullptr = plausible gateway for a host with address localIp (netmask 0 = unknown).
static const char *GatewayFault(u32 gw, u32 localIp, u32 netmask) {
    if (!IsUnicast(gw))
        return "not a unicast address";
    if (gw == localIp)
        return "own address";
    if (netmask != 0) {
        const u32 host = gw & ~netmask;
        if ((gw & netmask) != (localIp & netmask))
            return "outside own subnet";
        if (host == 0 || host == ~netmask)
            return "network or broadcast address of own subnet";
    }
    return nullptr;
}

RouteResult ParseRouteTable(const void *table, s32 room, s32 ret, s32 len, u32 localIp, u32 netmask) {
    RouteResult r;
    memset(&r, 0, sizeof(r));
    r.code = ROUTE_OK;
    r.why = nullptr;

    const s32 entrySize = static_cast<s32>(sizeof(SO::RouteEntry));
    if (ret < 0) {
        r.code = ROUTE_CALL_FAILED;  // the buffer may hold anything: not looked at
        return r;
    }
    if (table == nullptr || room <= 0 || len <= 0 || len > room || len % entrySize != 0) {
        r.code = ROUTE_BAD_LENGTH;
        return r;
    }
    const u8 *b = static_cast<const u8 *>(table);
    if (len == room) {
        // Length untouched and nothing written: a Dolphin without case 0x4006.
        s32 i = 0;
        while (i < len && b[i] == 0) ++i;
        if (i == len) {
            r.code = ROUTE_NOT_ANSWERED;
            return r;
        }
    }

    // The first PLAUSIBLE default route wins. Its position means nothing (hardware lists it last,
    // Dolphin first).
    r.entries = static_cast<u32>(len / entrySize);
    const SO::RouteEntry *routes = static_cast<const SO::RouteEntry *>(table);
    bool chosen = false;
    for (u32 i = 0; i < r.entries; ++i) {
        const SO::RouteEntry &e = routes[i];
        const u32 dest = ReadU32(e.dest);
        const u32 mask = ReadU32(e.netmask);
        const u32 gw = ReadU32(e.gateway);
        const u32 flags = ReadU32(e.flags);
        if (dest != 0 || mask != 0 || gw == 0 || (flags & 1) == 0)
            continue;  // not a default route
        ++r.defaults;
        if (chosen)
            continue;  // only counted
        const char *fault = GatewayFault(gw, localIp, netmask);
        if (fault == nullptr) {
            chosen = true;
            r.gateway = gw;
            r.index = i;
            r.flags = flags;
        } else if (r.why == nullptr) {
            r.rejected = gw;
            r.why = fault;
        }
    }
    if (chosen) {
        r.rejected = 0;  // an earlier refusal only matters if nothing was chosen
        r.why = nullptr;
    } else {
        r.code = r.defaults == 0 ? ROUTE_NO_DEFAULT : ROUTE_IMPLAUSIBLE;
    }
    return r;
}

#if PCP_USE_INTERFACE_OPT
// Netmask of the own address from the address table (0x4003), 0 = unknown. Same call as the
// game's getlocalhost(). Only believed if address, netmask and broadcast fit each other.
static u32 ReadNetmask() {
    static SO::IPAddrEntry sTable[5] __attribute((aligned(0x20)));
    memset(sTable, 0, sizeof(sTable));
    s32 len = sizeof(sTable);
    const s32 entrySize = static_cast<s32>(sizeof(SO::IPAddrEntry));
    const s32 ret = SO::GetInterfaceOpt(nullptr, SO::SOL_CONFIG, SO::CONFIG_IP_ADDR_TABLE, sTable, &len);
    if (ret == 0 && len > 0 && len <= static_cast<s32>(sizeof(sTable)) && len % entrySize == 0) {
        for (s32 i = 0; i < len / entrySize; ++i) {
            const u32 addr = ReadU32(sTable[i].addr);
            const u32 netmask = ReadU32(sTable[i].netmask);
            const u32 bcast = ReadU32(sTable[i].bcastAddr);
            const u32 inv = ~netmask;
            const bool contiguous = (inv & (inv + 1)) == 0;
            const bool sane = inv >= 0x3 && inv <= 0x00FFFFFF;  // between /8 and /30
            if (addr == ctx.localIp && contiguous && sane && bcast == (addr | inv)) {
                ctx.flags &= ~FLAG_IFOPT_REJECTED;
                return netmask;
            }
        }
    } else if (ret < 0) {
        ctx.soError = ret;
    }
    ctx.flags |= FLAG_IFOPT_REJECTED;
    return 0;
}
#endif

// Own handle on /dev/net/ip/top, Dolphin only. Opened once and NEVER closed: in Dolphin all
// handles share one device object, and closing ours stops the replies to all of the game's
// socket calls. After a failed open nothing is retried; lookups fall back to guessing.
static s32 TopHandle() {
    static s32 sFd = -1;
    static bool sTried = false;
    if (!sTried) {
        sTried = true;
        sFd = IOS::Open(SO::NET_IP_TOP_PATH, IOS::MODE_NONE);
        if (sFd >= 0) {
            PCP_LOG("PCP: gateway: own handle %d on %s, kept open for the whole run (Dolphin)\n", sFd, SO::NET_IP_TOP_PATH);
        } else {
            PCP_LOG("PCP: gateway: open of %s failed (%d), not tried again in this run\n", SO::NET_IP_TOP_PATH, sFd);
        }
    }
    return sFd;
}

// Reads the routing table (0x4006) into sRoutes. Returns the call's result; len = bytes written.
//   Console: through the game's SOGetInterfaceOpt.
//   Dolphin: own ioctlv with a zeroed buffer. Dolphin starts writing at the offset given by the
//     second word of the buffer, and the game's wrapper passes an unzeroed heap block (so -28).
static s32 CallRouteTable(s32 &len) {
    memset(sRoutes, 0, sizeof(sRoutes));
    len = sizeof(sRoutes);
    if (!Dolphin::IsEmulator())
        return SO::GetInterfaceOpt(nullptr, SO::SOL_CONFIG, SO::CONFIG_ROUTE_TABLE, sRoutes, &len);

    const s32 fd = TopHandle();
    if (fd < 0)
        return fd;
    memset(sIn, 0, sizeof(sIn));
    memset(sLen, 0, sizeof(sLen));
    sIn[0] = static_cast<u32>(SO::SOL_CONFIG);
    sIn[1] = static_cast<u32>(SO::CONFIG_ROUTE_TABLE);
    sLen[0] = sizeof(sRoutes);
    sVec[0].address = sIn;
    sVec[0].size = 8;
    sVec[1].address = sRoutes;
    sVec[1].size = sizeof(sRoutes);
    sVec[2].address = sLen;
    sVec[2].size = 4;
    // No cache maintenance needed: Dolphin only.
    const s32 ret = IOS::IOCtlv(fd, static_cast<IOS::IOCtlType>(SO::IOCTLV_GET_INTERFACE_OPT), 1, 2, sVec);
    len = static_cast<s32>(sLen[0]);
    return ret;
}

// NAT-PMP carries no nonce or client address. Never target a guess or depend on an
// override alone. Recheck the local address and actual default route before sending.
static bool IsPrivateV4(u32 ip) {
    return ip >> 24 == 10 || ip >> 20 == 0xac1 || ip >> 16 == 0xc0a8;
}

static u32 NatPmpGateway() {
    if (!PCP_ENABLE_NATPMP || !IsPrivateV4(ctx.localIp) || static_cast<u32>(SO::GetHostID()) != ctx.localIp)
        return 0;
    s32 len = 0;
    const s32 ret = CallRouteTable(len);
    const RouteResult route = ParseRouteTable(sRoutes, sizeof(sRoutes), ret, len, ctx.localIp, 0);
    return route.code == ROUTE_OK ? route.gateway : 0;
}

static void AddCandidate(u32 ip) {
    const u32 room = sizeof(ctx.candidates) / sizeof(ctx.candidates[0]);
    if (ip == 0 || ip == ctx.localIp)
        return;
    for (u32 i = 0; i < ctx.candidateCount; ++i)
        if (ctx.candidates[i] == ip)
            return;
    if (ctx.candidateCount < room)
        ctx.candidates[ctx.candidateCount++] = ip;
}

static inline u32 CandidateOrZero(u32 i) {  // for the log line only
    return i < ctx.candidateCount ? ctx.candidates[i] : 0;
}

static void LogRouteFailure(const RouteResult &r, s32 ret, s32 len, u32 mask, const char *via) {
    switch (r.code) {
        case ROUTE_CALL_FAILED:
            PCP_LOG("PCP: gateway: route table call failed (%s, ret %d)\n", via, ret);
            break;
        case ROUTE_BAD_LENGTH:
            PCP_LOG("PCP: gateway: route table invalid (%s, ret %d, length %d, room %d, entry size 24)\n", via, ret, len, static_cast<s32>(sizeof(sRoutes)));
            break;
        case ROUTE_NOT_ANSWERED:
            PCP_LOG("PCP: gateway: route table invalid (%s, length unchanged, all %d bytes zero: option 0x4006 not answered)\n", via, static_cast<s32>(sizeof(sRoutes)));
            break;
        case ROUTE_NO_DEFAULT:
            PCP_LOG("PCP: gateway: no default route (dest 0, netmask 0, gateway != 0, flags & 1) in %u entries (%s)\n", r.entries, via);
            break;
        default:
            PCP_LOG("PCP: gateway: default route %u.%u.%u.%u rejected, %s (local %u.%u.%u.%u, netmask %08x, default routes %u of %u entries, %s)\n", PCP_IP4(r.rejected), r.why, PCP_IP4(ctx.localIp),
              mask, r.defaults, r.entries, via);
            break;
    }
}

// Fills ctx.candidates for the next MAP attempt. Runs on a tick of its own. false: no candidate.
static bool ResolveGateway() {
    ctx.candidateCount = 0;
    ctx.candidateIdx = 0;
    ctx.flags &= ~(FLAG_GATEWAY_UNCHECKED | FLAG_GATEWAY_GUESSED);

    // 1. Override: the only address asked, the table is not read.
    const u32 fixed = sGatewayOverride;
    if (fixed != 0 && fixed != ctx.localIp) {
        AddCandidate(fixed);
        PCP_LOG("PCP: gateway %u.%u.%u.%u (override, route table not read)\n", PCP_IP4(fixed));
        return true;
    }
    if (fixed != 0) {
        PCP_LOG("PCP: gateway: override %u.%u.%u.%u is the own address, ignored\n", PCP_IP4(fixed));
    }

    // 2. Default route of the routing table.
    u32 mask = 0;
#if PCP_USE_INTERFACE_OPT
    mask = ReadNetmask();
#endif
    s32 len = 0;
    const s32 ret = CallRouteTable(len);
    const RouteResult r = ParseRouteTable(sRoutes, sizeof(sRoutes), ret, len, ctx.localIp, mask);
    const char *via = Dolphin::IsEmulator() ? "own ioctlv, Dolphin" : "SOGetInterfaceOpt";
    (void)via;  // only used by PCP_LOG

    if (r.code == ROUTE_OK) {
        AddCandidate(r.gateway);
        if (mask == 0)
            ctx.flags |= FLAG_GATEWAY_UNCHECKED;
        PCP_LOG("PCP: gateway %u.%u.%u.%u from route table (%s, flags %08x, entry %u of %u, default routes %u, %s)\n", PCP_IP4(r.gateway), via, r.flags, r.index, r.entries, r.defaults,
          mask != 0 ? "subnet checked" : (PCP_USE_INTERFACE_OPT ? "subnet NOT checked: address table refused" : "subnet NOT checked: PCP_USE_INTERFACE_OPT 0"));
        return true;
    }
    if (r.code == ROUTE_CALL_FAILED)
        ctx.soError = ret;
    LogRouteFailure(r, ret, len, mask, via);

    // 3. Guess: last server that answered, then first and last host of the subnet (/24 without
    //    a known netmask).
    const u32 m = mask != 0 ? mask : 0xFFFFFF00;
    const u32 net = ctx.localIp & m;
    AddCandidate(ctx.gateway);
    AddCandidate(net | 1);
    AddCandidate((net | ~m) - 1);
    if (ctx.candidateCount == 0)
        return false;
    ctx.flags |= FLAG_GATEWAY_GUESSED;
    PCP_LOG("PCP: gateway: guessing: %u.%u.%u.%u %u.%u.%u.%u %u.%u.%u.%u\n", PCP_IP4(CandidateOrZero(0)), PCP_IP4(CandidateOrZero(1)), PCP_IP4(CandidateOrZero(2)));
    return true;
}

// ---------------------------------------------------------------------------------------------
// Delete targets
//
// Servers that may hold a mapping we cannot confirm: a request went out, but no answer came
// back, or the lease ran out while a renewal was under way. Each of them gets a delete when PCP
// is switched off or the session ends. A server leaves the list once a delete to it went out,
// or when it answers for itself.
// ---------------------------------------------------------------------------------------------

static Proto LeaseProto() {
    return ctx.leasePmp ? PROTO_NATPMP : PROTO_PCP;
}

static bool IsDeleteTarget(u32 addr, Proto proto) {
    for (u32 i = 0; i < ctx.deleteTargetCount; ++i) {
        if (ctx.deleteTargets[i].addr == addr && ctx.deleteTargets[i].proto == proto)
            return true;
    }
    return false;
}

static void AddDeleteTarget(u32 addr, Proto proto) {
    if (addr == 0 || IsDeleteTarget(addr, proto))
        return;
    if (ctx.deleteTargetCount == MAX_DELETE_TARGETS) {
        ctx.flags |= FLAG_RELEASE_UNCONFIRMED;
        // A confirmed lease takes precedence over an unanswered probe: the last entry of the list
        // gives way to it. Any other new target is dropped.
        if (!ctx.active || addr != ctx.gateway || proto != LeaseProto())
            return;
        --ctx.deleteTargetCount;
    }
    DeleteTarget &t = ctx.deleteTargets[ctx.deleteTargetCount++];
    t.addr = addr;
    t.proto = proto;
}

static void RemoveDeleteTarget(u32 addr, Proto proto) {
    for (u32 i = 0; i < ctx.deleteTargetCount; ++i) {
        if (ctx.deleteTargets[i].addr == addr && ctx.deleteTargets[i].proto == proto) {
            ctx.deleteTargets[i] = ctx.deleteTargets[--ctx.deleteTargetCount];
            return;
        }
    }
}

static void AddUnansweredCandidates(u32 answered) {
    for (u32 i = 0; i < ctx.candidateCount; ++i) {
        const bool sentTo = (ctx.sentMask & (1u << i)) != 0;
        if (sentTo && ctx.candidates[i] != answered)
            AddDeleteTarget(ctx.candidates[i], PROTO_PCP);
    }
    if (ctx.pmpSent && ctx.candidates[ctx.candidateIdx] != answered)
        AddDeleteTarget(ctx.candidates[ctx.candidateIdx], PROTO_NATPMP);
}

// A renewal can cross a firmware change: the request in the protocol the lease does NOT use may
// have created a second mapping. Queue a delete for it, but only when the lease really ends.
static void AddOtherProtocolDeleteTarget() {
    if (ctx.state != STATE_RENEWING)
        return;
    if (ctx.leasePmp && ctx.step == STEP_AWAIT_VERSION)
        AddDeleteTarget(ctx.gateway, PROTO_PCP);  // PCP request out, no version refusal yet
    if (!ctx.leasePmp && ctx.pmpSent)
        AddDeleteTarget(ctx.gateway, PROTO_NATPMP);
}

// ---------------------------------------------------------------------------------------------
// State transitions
// ---------------------------------------------------------------------------------------------

// A refusal names a wait time (RFC 6887 sections 8.3 and 11.4). No MAP or renewal goes out
// before it, whatever state it comes from. Only an ANNOUNCE lifts it (see Listen).
static u64 AfterServerWait(u64 at) {
    return at < ctx.serverWaitUntil ? ctx.serverWaitUntil : at;
}

static void EnterBackoff(u64 now, Error error, u32 seconds) {
    ctx.error = error;
    ctx.state = STATE_BACKOFF;
    ctx.retryAt = AfterServerWait(now + SecToTicks(seconds));
    const u32 waitSec = static_cast<u32>((ctx.retryAt - now) / static_cast<u64>(OS::GetTimerClock()));
    PCP_LOG("PCP: failed, error %d result %d so %d, retry in %u s\n", error, ctx.pcpResult, ctx.soError, waitSec);
}

// Failure without a wait time from the router: 30 s, 60 s, ... up to 10 min.
static void EnterBackoffProgressive(u64 now, Error error) {
    const u32 seconds = ctx.backoffSec;
    ctx.backoffSec = seconds * 2 > BACKOFF_MAX_SEC ? BACKOFF_MAX_SEC : seconds * 2;
    EnterBackoff(now, error, seconds);
}

static void DropMapping() {
    ctx.active = false;
    ctx.leasePmp = false;
    ctx.flags &= ~FLAG_NAT_PMP;
    ctx.externalPort = 0;
    ctx.externalIp = 0;
    ctx.lifetime = 0;
    ctx.haveEpoch = false;
    ctx.flags &= ~(FLAG_EXT_PORT_DIFFERS | FLAG_EXT_ADDR_NOT_PUBLIC | FLAG_LEASE_SHORTENED | FLAG_LEASE_NOT_EXTENDED | FLAG_EXT_ADDR_UNKNOWN);
}

static void StartTransaction(Op op, u64 now) {
    static const State states[] = {STATE_PROBING, STATE_RENEWING, STATE_RELEASING};  // by Op
    if (op == OP_DELETE)
        AddOtherProtocolDeleteTarget();
    ctx.step = STEP_NONE;
    ctx.pmpRound = false;
    ctx.pmpSent = false;
    ctx.op = op;
    ctx.state = states[op];
    ctx.txStartedAt = now;
    ctx.attempt = 0;
    ctx.sendOk = 0;
    ctx.sentMask = 0;
    ctx.rtoDeadline = now;  // first request goes out on the next tick
    ctx.retryDeferred = false;
    ctx.drained = false;
    ctx.announceUsed = false;
    ctx.sockSkips = 0;
    ctx.sockWait = 0;
    ctx.otherVersionSeen = false;
    ctx.sockNeedsCheck = true;  // one look at the descriptor per transaction
    if (op == OP_MAP) {
        ctx.pcpResult = -1;  // "no result yet" must not look like an earlier SUCCESS (0)
        ctx.candidateCount = 0;  // the gateway is resolved on the next tick
        ctx.candidateIdx = 0;
    }
}

// Starts a new MAP attempt: identity (once), local address, socket.
static void Begin(u64 now) {
    if (!ctx.haveSerno) {
        u32 serno = 0;
        if (!ReadSerno(serno)) {
            ctx.fatal = true;
            ctx.error = ERR_SERNO;
            ctx.state = STATE_DISABLED;
            PCP_LOG("PCP: no SERNO, disabled\n");
            return;
        }
        ctx.haveSerno = true;
        ctx.serno = serno;
        ctx.internalPort = static_cast<u16>(22000 + serno % 1000);
        MakeNonce(ctx.nonce, serno, ctx.internalPort);
    }

    const u32 ip = static_cast<u32>(SO::GetHostID());  // 0 = no address yet
    if (ip == 0 || (ip >> 24) == 127) {
        EnterBackoffProgressive(now, ERR_NO_LOCAL_IP);
        return;
    }
    if (ip != ctx.localIp)
        ctx.restartPort = 0;
    if (ctx.localIp != 0 && ip != ctx.localIp && ctx.deleteTargetCount != 0) {
        // The router knows mappings by their internal address, so the old ones cannot be deleted
        // from the new address. They run out on their own.
        ctx.deleteTargetCount = 0;
        ctx.flags |= FLAG_RELEASE_UNCONFIRMED;
    }
    ctx.localIp = ip;

    bool later;
    const Error sockError = EnsureSocket(later);
    if (sockError != ERR_NONE) {
        // A passing error gets one quick retry, then the normal 30 s, 60 s, ...
        if (later && !ctx.quickRetryUsed) {
            ctx.quickRetryUsed = true;
            EnterBackoff(now, sockError, SOCK_RETRY_SEC);
        } else {
            EnterBackoffProgressive(now, sockError);
        }
        return;
    }
    StartTransaction(OP_MAP, now);
}

static void StartRenew(u64 now) {
    // A new address from DHCP: the old mapping points to the old one, so map from scratch.
    const u32 ip = static_cast<u32>(SO::GetHostID());
    if (ip != 0 && ip != ctx.localIp) {
        DropMapping();
        Begin(now);
        return;
    }
    StartTransaction(OP_RENEW, now);
}

// A renewal failed: no answer, or a refusal that leaves the mapping in place. The mapping lives
// until its lease runs out (RFC 6887 section 15). Next try after half of what is left, but not
// before notBefore.
static void RenewFailed(u64 now, Error error, u64 notBefore) {
    const u64 minDelay = SecToTicks(MIN_RENEW_DELAY_SEC);
    const u64 half = ctx.expiresAt > now ? (ctx.expiresAt - now) / 2 : 0;
    u64 at = now + (half < minDelay ? minDelay : half);
    if (at < notBefore)
        at = notBefore;
    ctx.renewAt = AfterServerWait(at);
    ctx.error = error;
    ctx.state = STATE_ACTIVE;
}

// The lease ran out. Tick() calls this only after the running transaction could still read an
// answer that was already waiting.
static void LeaseExpired(u64 now) {
    PCP_LOG("PCP: lease ran out without a renewal\n");
    AddDeleteTarget(ctx.gateway, LeaseProto());
    AddOtherProtocolDeleteTarget();

    // Nothing failed: no error, and no renewal of this round sent yet (one that is only just
    // starting, e.g. right after a pause without ticks).
    const bool renewalNotSent = ctx.state == STATE_ACTIVE || (ctx.state == STATE_RENEWING && ctx.sendOk == 0);
    const bool nothingFailed = ctx.error == ERR_NONE && renewalNotSent;
    const Error lastError = ctx.error;
    DropMapping();
    if (nothingFailed) {
        // The router kept answering but never extended, or ticks paused. Map anew after 1 s: such
        // a router names the time left in whole seconds, so its own end may come a second later.
        EnterBackoff(now, ERR_LEASE_LOST, 1);
    } else {
        // Renewals went unanswered or were refused. A refusal stays visible ("PCP E<n>").
        EnterBackoffProgressive(now, lastError == ERR_SERVER_RESULT ? ERR_SERVER_RESULT : ERR_LEASE_LOST);
    }
}

static void SendPendingDeletes();

static void FinishRelease(bool confirmed) {
    DropMapping();
    if (confirmed)
        ctx.flags &= ~FLAG_RELEASE_UNCONFIRMED;
    else
        ctx.flags |= FLAG_RELEASE_UNCONFIRMED;
    ctx.state = sEnableRequest ? STATE_IDLE : STATE_DISABLED;
    PCP_LOG("PCP: released (%s)\n", confirmed ? "confirmed" : "unconfirmed");
    SendPendingDeletes();  // other servers that may still hold a mapping of ours
}

// The running transaction failed. serverWaitSec != 0: the router refused and named this wait.
static void FailTransaction(u64 now, Error error, u32 serverWaitSec) {
    const bool refused = serverWaitSec != 0;

    if (ctx.op == OP_DELETE) {
        const Proto proto = LeaseProto();  // FinishRelease forgets the lease
        FinishRelease(false);
        // No delete left the client. Keep the target for the next cleanup opportunity.
        if (ctx.sendOk == 0)
            AddDeleteTarget(ctx.gateway, proto);
        return;
    }

    // A NAT-PMP refusal carries no statement about a previous grant. Keep its
    // expiration and its cleanup protocol even if a PCP probe gets denied.
    const bool withdrawn = refused && !ctx.leasePmp && !(ctx.flags & FLAG_NAT_PMP_ERROR) && ctx.rejectResult == RESULT_NOT_AUTHORIZED;
    if (ctx.op == OP_RENEW && !refused)
        AddOtherProtocolDeleteTarget();
    if (ctx.op == OP_RENEW && !withdrawn) {
        // No answer, or a refusal like NO_RESOURCES: the mapping lives until its lease runs out.
        RenewFailed(now, error, refused ? now + SecToTicks(serverWaitSec) : 0);
        return;
    }

    // The MAP failed, or the renewal got NOT_AUTHORIZED: port sharing was withdrawn (the
    // FRITZ!Box answers so when the option is switched off) and the router no longer holds it.
    if (ctx.op == OP_MAP)
        AddUnansweredCandidates(refused ? ctx.gateway : 0);
    DropMapping();
    if (refused)
        EnterBackoff(now, error, serverWaitSec);
    else
        EnterBackoffProgressive(now, error);
}

// The session is over (or the socket layer is gone). The descriptor number is kept: whoever uses
// it next checks it first, so a socket that survived is reused instead of leaked.
static void ForgetSession() {
    ctx.sockNeedsCheck = true;
    if (ctx.deleteTargetCount != 0)
        ctx.flags |= FLAG_RELEASE_UNCONFIRMED;
    ctx.deleteTargetCount = 0;
    DropMapping();

    // Answers and errors of the old session say nothing about the new one. ERR_HOOK and
    // ERR_SERNO are fatal and stay.
    ctx.rejectResult = 0;
    ctx.serverWaitUntil = 0;
    ctx.flags &= ~(FLAG_FOREIGN_NONCE | FLAG_NAT_BEFORE_SERVER | FLAG_NAT_PMP_ERROR);
    ctx.restartPort = 0;
    ctx.pmpSent = false;
    ctx.backoffSec = BACKOFF_FIRST_SEC;
    ctx.quickRetryUsed = false;
    if (!ctx.fatal) {
        ctx.error = ERR_NONE;
        ctx.pcpResult = -1;
        ctx.state = sEnableRequest ? STATE_IDLE : STATE_DISABLED;
    }
}

// ---------------------------------------------------------------------------------------------
// Requests
// ---------------------------------------------------------------------------------------------

static u32 CurrentTarget() {
    return ctx.op == OP_MAP ? ctx.candidates[ctx.candidateIdx] : ctx.gateway;
}

// MAP request, RFC 6887 figure 2 (header) + figure 9 (MAP).
static void BuildRequest(Op op) {
    u8 *p = sTx;
    memset(p, 0, MAP_SIZE);
    p[PCP_OFF_VERSION] = PCP_VERSION;
    p[PCP_OFF_OPCODE] = OPCODE_MAP;
    WriteU32(p + PCP_OFF_LIFETIME, op == OP_DELETE ? 0 : PCP_REQUESTED_LIFETIME_SEC);
    WriteV4Mapped(p + PCP_OFF_CLIENT_ADDR, ctx.localIp);
    memcpy(p + PCP_OFF_NONCE, ctx.nonce, NONCE_SIZE);
    p[PCP_OFF_PROTOCOL] = IP_PROTO_UDP;
    WriteU16(p + PCP_OFF_INTERNAL_PORT, ctx.internalPort);

    if (op == OP_DELETE)
        return;  // RFC 6887 section 15.1: leave both suggested external fields zero

    if (ctx.active) {
        // Renewal: suggest the last assigned address and port.
        WriteU16(p + PCP_OFF_EXTERNAL_PORT, ctx.externalPort);
        memcpy(p + PCP_OFF_EXTERNAL_ADDR, ctx.externalAddr, ADDR_SIZE);
    } else {
        // New mapping: external port 0 and address ::ffff:0.0.0.0 = no preference. Behind CGNAT
        // a specific wish may be refused; the port that counts is the one in the response.
#if !PCP_SUGGEST_V6_UNSPECIFIED
        WriteV4Mapped(p + PCP_OFF_EXTERNAL_ADDR, 0);
#endif
    }
}

// RFC 6886 sections 3.3 and 3.4. Never use an internal port of zero (delete-all).
static void BuildNatPmpRequest(Op op, u32 target) {
    memset(sTx, 0, PMP_MAP_REQUEST_SIZE);
    sTx[PMP_OFF_VERSION] = PMP_VERSION;
    sTx[PMP_OFF_OPCODE] = PMP_UDP;
    WriteU16(sTx + PMP_OFF_REQ_INTERNAL_PORT, ctx.internalPort);
    if (op == OP_DELETE)
        return;  // RFC 6886 section 3.4: suggested port and lifetime zero
    u16 suggested = ctx.internalPort;
    if (op == OP_RENEW)
        suggested = ctx.externalPort;
    else if (target == ctx.restartGateway && ctx.restartPort != 0)
        suggested = ctx.restartPort;
    WriteU16(sTx + PMP_OFF_REQ_EXTERNAL_PORT, suggested);
    WriteU32(sTx + PMP_OFF_REQ_LIFETIME, PCP_REQUESTED_LIFETIME_SEC);
}

static s32 SendRequest(Op op, u32 target, Proto proto) {
    if (proto == PROTO_NATPMP)
        BuildNatPmpRequest(op, target);
    else
        BuildRequest(op);
    const SO::SockAddrIn to = MakeAddr(target, SERVER_PORT);
    const s32 size = proto == PROTO_NATPMP ? PMP_MAP_REQUEST_SIZE : MAP_SIZE;
    const s32 sent = SO::SendTo(ctx.sock, sTx, size, 0, &to);
    return sent >= 0 && sent != size ? SO::E_AGAIN : sent;
}

// Sends DELETE_COPIES deletes to every delete target, without waiting for answers. A target
// leaves the list once one of its deletes went out. If the socket is not usable right now, or
// every send fails, it stays for a later attempt (e.g. at the session end).
static void SendPendingDeletes() {
    if (ctx.deleteTargetCount == 0)
        return;
    ctx.flags |= FLAG_RELEASE_UNCONFIRMED;
    if (CheckSocket() != SOCK_OURS)
        return;

    u32 i = 0;
    while (i < ctx.deleteTargetCount) {
        const DeleteTarget t = ctx.deleteTargets[i];
        if (t.proto == PROTO_NATPMP && NatPmpGateway() != t.addr) {
            ++i;  // NAT-PMP only to the verified default gateway; kept for later
            continue;
        }
        bool sent = false;
        for (u32 copy = 0; copy < DELETE_COPIES; ++copy) {
            const s32 ret = SendRequest(OP_DELETE, t.addr, t.proto);
            if (ret >= 0)
                sent = true;
            else
                ctx.soError = ret;
        }
        if (sent)
            ctx.deleteTargets[i] = ctx.deleteTargets[--ctx.deleteTargetCount];  // i now holds the next one
        else
            ++i;
    }
}

// Delete without waiting for the answer, for when no further tick can be expected. Goes to the
// server that granted the mapping, to every candidate the running MAP has sent to (no answer does
// not mean no mapping), and to the delete targets of earlier requests.
static void BestEffortDelete() {
    if (ctx.active || ctx.state == STATE_RELEASING)
        AddDeleteTarget(ctx.gateway, LeaseProto());
    AddOtherProtocolDeleteTarget();
    if (ctx.state == STATE_PROBING)
        AddUnansweredCandidates(0);
    SendPendingDeletes();
}

// ---------------------------------------------------------------------------------------------
// Responses
// ---------------------------------------------------------------------------------------------

// Private, shared (CGNAT, RFC 6598), link-local, 0.x or loopback.
static bool IsNotPublic(u32 ip) {
    const u32 a = ip >> 24;
    const u32 b = (ip >> 16) & 0xff;
    return a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168) || (a == 100 && b >= 64 && b <= 127) || (a == 169 && b == 254) || a == 0 || a == 127;
}

static void OnMapped(u64 now, u32 server, u32 lifetime, u16 externalPort, const u8 *externalAddr) {
    static const u8 V4_MAPPED_PREFIX[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    const bool pmp = externalAddr == nullptr;  // no external address in NAT-PMP MAP
    const bool wasActive = ctx.active;
    const bool wasPmp = ctx.leasePmp;
    const u64 oldExpiresAt = ctx.expiresAt;
    const u16 oldExternalPort = ctx.externalPort;

    if (lifetime > MAX_LIFETIME_SEC)
        lifetime = MAX_LIFETIME_SEC;

    // Use this protocol's own send time on NAT-PMP and for delayed PCP replies.
    // Retransmissions have no transaction ID, so the precise send is ambiguous.
    u64 sentAt = pmp ? ctx.pmpSentAt : ctx.pcpSentAt;
    if (!pmp && ctx.op == OP_MAP) {
        for (u32 i = 0; i < ctx.candidateCount; ++i) {
            if (ctx.candidates[i] == server)
                sentAt = ctx.candidateSentAt[i];
        }
    }
    const bool lateAnswer = now - sentAt > MsToTicks(LATE_ANSWER_MS);
    const u64 base = (lateAnswer || pmp) ? sentAt : now;

    if (ctx.op == OP_MAP)
        AddUnansweredCandidates(server);
    // There is now one known forwarding rule for this gateway, IP and internal
    // UDP port. An older unresolved probe must never delete that active rule.
    RemoveDeleteTarget(server, PROTO_PCP);
    RemoveDeleteTarget(server, PROTO_NATPMP);
    ctx.gateway = server;
    ctx.restartPort = 0;
    ctx.active = true;
    ctx.leasePmp = pmp;
    ctx.externalPort = externalPort;
    ctx.ipCheckAt = now + SecToTicks(IP_CHECK_SEC);
    if (pmp) {
        ctx.pcpResult = -1;
        ctx.pmpCheckAt = now + SecToTicks(PMP_CHECK_SEC);
        if (!wasPmp) {
            // WAN address unknown until an address response (NatPmpAddress) names it.
            memset(ctx.externalAddr, 0, sizeof(ctx.externalAddr));
            WriteV4Mapped(ctx.externalAddr, 0);
        }
    } else {
        memcpy(ctx.externalAddr, externalAddr, sizeof(ctx.externalAddr));
    }
    ctx.lifetime = lifetime;
    ctx.expiresAt = base + SecToTicks(lifetime);
    ctx.error = ERR_NONE;
    ctx.rejectResult = 0;
    ctx.serverWaitUntil = 0;
    ctx.backoffSec = BACKOFF_FIRST_SEC;
    ctx.quickRetryUsed = false;
    ctx.state = STATE_ACTIVE;

    // Flags describe the current mapping; FLAG_EXT_PORT_CHANGED and FLAG_SOCKET_REPLACED are sticky.
    u32 flags = ctx.flags
      & ~(FLAG_EXT_PORT_DIFFERS | FLAG_EXT_ADDR_NOT_PUBLIC | FLAG_EXT_ADDR_UNKNOWN | FLAG_LEASE_SHORTENED | FLAG_LEASE_NOT_EXTENDED | FLAG_NAT_BEFORE_SERVER | FLAG_FOREIGN_NONCE
        | FLAG_RELEASE_UNCONFIRMED | FLAG_NAT_PMP | FLAG_NAT_PMP_ERROR);
    if (pmp)
        flags |= FLAG_NAT_PMP;
    if (externalPort != ctx.internalPort)
        flags |= FLAG_EXT_PORT_DIFFERS;
    if (wasActive && externalPort != oldExternalPort)
        flags |= FLAG_EXT_PORT_CHANGED;
    if (lifetime < PCP_REQUESTED_LIFETIME_SEC)
        flags |= FLAG_LEASE_SHORTENED;

    const u32 v4 = ReadU32(ctx.externalAddr + V4_MAPPED_IPV4);
    if (memcmp(ctx.externalAddr, V4_MAPPED_PREFIX, V4_MAPPED_IPV4) == 0 && (!pmp || v4 != 0)) {
        ctx.externalIp = v4;
        // The router's WAN address is not public: another NAT (CGNAT or a second router) is in front.
        if (IsNotPublic(ctx.externalIp))
            flags |= FLAG_EXT_ADDR_NOT_PUBLIC;
    } else {
        ctx.externalIp = 0;
        flags |= FLAG_EXT_ADDR_UNKNOWN;
    }

    // Some routers answer a renewal with the time that is left instead of a new lifetime. That is
    // only noted: the next renewal is due at half of what the router granted, whatever it was
    // (RFC 6887 section 11.2.1). A router that really never extends lets the mapping run out, and
    // the next renewal creates it anew.
    if (wasActive && ctx.op == OP_RENEW && ctx.expiresAt <= oldExpiresAt + SecToTicks(2))
        flags |= FLAG_LEASE_NOT_EXTENDED;
    const u32 delay = lifetime / 2;
    ctx.renewAt = base + SecToTicks(delay < MIN_RENEW_DELAY_SEC ? MIN_RENEW_DELAY_SEC : delay);
    ctx.listenAt = now + MsToTicks(LISTEN_INTERVAL_MS);
    ctx.flags = flags;

    PCP_LOG("%s: %s, port %u -> external %u, lifetime %u s, flags %x\n", pmp ? "NAT-PMP" : "PCP", wasActive ? "renewed" : "mapped", ctx.internalPort, externalPort, lifetime, flags);
}

static void OnServerError(u64 now, u32 server, u32 result, u32 retryAfter) {
    ctx.flags &= ~FLAG_NAT_PMP_ERROR;
    ctx.gateway = server;  // whoever answers with our nonce is the PCP server, also when it refuses
    ctx.rejectResult = static_cast<s32>(result);
    PCP_LOG("PCP: router %u.%u.%u.%u answered result %u (%s)\n", PCP_IP4(server), result, GetResultName(static_cast<s32>(result)));
    if (result == RESULT_ADDRESS_MISMATCH)
        ctx.flags |= FLAG_NAT_BEFORE_SERVER;
    if (result == RESULT_NOT_AUTHORIZED)
        ctx.flags |= FLAG_FOREIGN_NONCE;
    if (ctx.op == OP_MAP)
        RemoveDeleteTarget(server, PROTO_PCP);  // it refused a MAP: no mapping of ours there

    // In an error response the lifetime field is the time to wait before asking again. It holds
    // for every later request, whatever state it comes from.
    const u32 wait = Clamp(retryAfter, SERVER_WAIT_MIN_SEC, SERVER_WAIT_MAX_SEC);
    ctx.serverWaitUntil = now + SecToTicks(wait);
    FailTransaction(now, ERR_SERVER_RESULT, wait);
}

// Only addresses this transaction has actually sent to.
static bool IsExpectedServer(u32 addr) {
    if (ctx.pmpRound)
        return addr == CurrentTarget();
    if (ctx.op != OP_MAP)
        return addr == ctx.gateway;
    for (u32 i = 0; i < ctx.candidateCount; ++i) {
        const bool sentTo = (ctx.sentMask & (1u << i)) != 0;
        if (sentTo && ctx.candidates[i] == addr)
            return true;
    }
    return false;
}

// RFC 6887 section 8.3: responses shorter than the header, longer than 1100 bytes or not a
// multiple of 4 are invalid and ignored.
static bool IsValidLength(s32 size) {
    return size >= HEADER_SIZE && size <= MAX_MESSAGE_SIZE && (size & 3) == 0;
}

// A MAP response for exactly our mapping. Checked before anything in it is acted on: the nonce,
// and also protocol and internal port (a response for another mapping of ours must not end,
// refuse or change this one). Error responses echo these fields as well.
static bool IsOurMapResponse(const u8 *p, s32 size) {
    if (!IsValidLength(size) || size < MAP_SIZE)
        return false;
    const bool isMapResponse = p[PCP_OFF_VERSION] == PCP_VERSION && p[PCP_OFF_OPCODE] == (RESPONSE_BIT | OPCODE_MAP);
    const bool ourNonce = memcmp(p + PCP_OFF_NONCE, ctx.nonce, NONCE_SIZE) == 0;
    const bool ourMapping = p[PCP_OFF_PROTOCOL] == IP_PROTO_UDP && ReadU16(p + PCP_OFF_INTERNAL_PORT) == ctx.internalPort;
    return isMapResponse && ourNonce && ourMapping;
}

// Smallest advance of the router's clock that is accepted after oursSec seconds of our own time.
// RFC 6887 section 8.5 allows 1/16 less, RFC 6886 section 3.6 1/8 less.
//   PCP:     1/4 less, on the console and in Dolphin (unchanged since v2.2).
//   NAT-PMP: 1/8 less as in the RFC on the console. In Dolphin 1/4 less, because the emulated
//            clock can run ahead of the router's (speed limit above 100 %). The RFC value also
//            catches a second router restart shortly after the first, which 1/4 can miss.
static u64 MinRouterAdvanceSec(u64 oursSec, Proto proto) {
    if (proto == PROTO_NATPMP && !Dolphin::IsEmulator())
        return oursSec - oursSec / 8;
    return oursSec - oursSec / 4;
}

// Server epoch (RFC 6887 section 8.5, RFC 6886 section 3.6). Records the epoch of this response
// and returns true if it shows that the router lost its state (restart) since the last response
// of the same protocol. Only "the router's time went back, or advanced clearly less than ours"
// counts. The other direction is left out on purpose: Dolphin's emulated clock can fall behind
// the router's, and that must not look like a restart. The first response of a mapping is only
// recorded.
static bool RecordEpoch(u64 now, u32 epoch, Proto proto) {
    bool restarted = false;
    if (ctx.haveEpoch && ctx.epochProto == proto) {
        const u64 ours = (now - ctx.epochAt) / static_cast<u64>(OS::GetTimerClock());
        if (proto == PROTO_NATPMP) {
            // Two seconds of tolerance as in RFC 6886; compared in 64 bits.
            restarted = static_cast<u64>(epoch) + 2 < ctx.epochPrev + MinRouterAdvanceSec(ours, proto);
        } else if (epoch < ctx.epochPrev && ctx.epochPrev - epoch > 1) {
            restarted = true;
        } else {
            const u64 theirs = epoch > ctx.epochPrev ? epoch - ctx.epochPrev : 0;
            restarted = theirs + 2 < MinRouterAdvanceSec(ours, proto);
        }
        if (restarted) {
            ctx.flags |= FLAG_SERVER_RESET;
            PCP_LOG("PCP: router epoch %u after %u: the router restarted\n", epoch, ctx.epochPrev);
        }
    }
    ctx.haveEpoch = true;
    ctx.epochProto = proto;
    ctx.epochPrev = epoch;
    ctx.epochAt = now;
    return restarted;
}

// Starts the MAP from scratch if the console moved: a new DHCP address, or (NAT-PMP) another
// default gateway. Queued replies for the old address must not be accepted. NAT-PMP passes the
// gateway it just read, because its replies carry neither a client address nor a nonce; PCP
// passes 0. Neither a missing route nor a missing address (SOGetHostID 0, e.g. while the link is
// down for a moment) proves a move; StartRenew treats 0 the same way. true: the running
// transaction was replaced.
static bool RestartIfNetworkChanged(u64 now, u32 server, u32 gateway) {
    if (gateway != 0) {
        if (gateway == server)
            return false;
    } else {
        const u32 ip = static_cast<u32>(SO::GetHostID());
        if (ip == 0 || ip == ctx.localIp)
            return false;
    }
    if (ctx.active) {
        AddDeleteTarget(ctx.gateway, LeaseProto());
        AddOtherProtocolDeleteTarget();
        DropMapping();
    } else if (ctx.state == STATE_PROBING) {
        AddUnansweredCandidates(0);
    }
    ctx.restartPort = 0;
    ctx.serverWaitUntil = 0;
    Begin(now);
    return true;
}

// RFC 6886 section 3.5, erratum 3618, plus the reflected UDP opcode used
// by some implementations. This is the only packet that may enable fallback.
static bool IsVersionRefusal(const u8 *p, s32 size) {
    if (size != PMP_HEADER_SIZE || p[PMP_OFF_VERSION] != PMP_VERSION || ReadU16(p + PMP_OFF_RESULT) != PMP_UNSUPPORTED_VERSION)
        return false;
    const u8 op = p[PMP_OFF_OPCODE];
    return op == 0 || op == RESPONSE_BIT || op == (RESPONSE_BIT | PMP_UDP);
}

static bool IsNatPmpMap(const u8 *p, s32 size) {
    return size == PMP_MAP_RESPONSE_SIZE && p[PMP_OFF_VERSION] == PMP_VERSION && p[PMP_OFF_OPCODE] == (RESPONSE_BIT | PMP_UDP) && ReadU16(p + PMP_OFF_RSP_INTERNAL_PORT) == ctx.internalPort;
}

static bool HandleNatPmp(u64 now, const u8 *p, s32 size, u32 server) {
    if (IsVersionRefusal(p, size)) {
        if (ctx.step != STEP_AWAIT_VERSION || ctx.op == OP_DELETE || server != CurrentTarget())
            return false;
        ctx.otherVersionSeen = true;
        if (!PCP_ENABLE_NATPMP || !IsPrivateV4(ctx.localIp) || (ctx.flags & FLAG_GATEWAY_GUESSED))
            return false;
        if (sGatewayOverride != 0 && NatPmpGateway() != server)
            return false;  // a configured remote PCP server cannot negotiate NAT-PMP
        // Only a single, verified default gateway may negotiate the switch.
        // Consume one E1 per PCP send. Duplicate replies cannot reset the retry budget.
        if (!ctx.pmpRound) {
            ctx.attempt = 1;
            ctx.pmpRound = true;
            PCP_LOG("PCP: gateway reports unsupported version, trying NAT-PMP\n");
        }
        ctx.sentMask = 0;  // this PCP attempt was explicitly refused
        ctx.step = STEP_SEND_NATPMP;
        ctx.rtoDeadline = now;
        return false;
    }

    if (!ctx.pmpSent || !IsNatPmpMap(p, size))
        return false;
    if (ctx.op != OP_DELETE) {
        const u32 gateway = NatPmpGateway();
        if (RestartIfNetworkChanged(now, server, gateway))
            return true;
        if (gateway == 0)
            return false;  // the default route cannot be confirmed right now
    }

    const u16 result = ReadU16(p + PMP_OFF_RESULT);
    const u16 externalPort = ReadU16(p + PMP_OFF_RSP_EXTERNAL_PORT);
    const u32 life = ReadU32(p + PMP_OFF_RSP_LIFETIME);
    if (result == 0) {
        if (ctx.op == OP_DELETE) {
            if (life != 0 || externalPort != 0)
                return false;
            FinishRelease(true);
            return true;
        }
        if (life == 0 || externalPort == 0)
            return false;
        RecordEpoch(now, ReadU32(p + PMP_OFF_EPOCH), PROTO_NATPMP);  // this grant renews it anyway
        OnMapped(now, server, life, externalPort, nullptr);
        return true;
    }

    ctx.gateway = server;
    ctx.pcpResult = -1;
    ctx.rejectResult = result;
    ctx.flags &= ~(FLAG_FOREIGN_NONCE | FLAG_NAT_BEFORE_SERVER);
    ctx.flags |= FLAG_NAT_PMP_ERROR;
    PCP_LOG("NAT-PMP: result %u (%s)\n", result, GetNatPmpResultName(result));
    // NAT-PMP does not return a retry lifetime. End this request even for an
    // unknown 16-bit code. Do not copy the MAP lifetime into the delay.
    const u32 wait = result == RESULT_NOT_AUTHORIZED ? SERVER_WAIT_MAX_SEC : SERVER_WAIT_MIN_SEC;
    ctx.serverWaitUntil = now + SecToTicks(wait);
    FailTransaction(now, ERR_SERVER_RESULT, wait);
    return true;
}

// Whether a PCP answer may be acted on now. Never during a NAT-PMP delete. In a NAT-PMP round
// only until its NAT-PMP request went out: a valid, nonce-matched PCP response in the same receive
// batch wins over an uncorrelated v0/E1, but once NAT-PMP went out, its answer is awaited.
static bool AcceptsPcpAnswer() {
    if (ctx.op == OP_DELETE && ctx.leasePmp)
        return false;
    return !ctx.pmpRound || ctx.step != STEP_NONE;
}

// true if the datagram ended the running transaction.
static bool HandleDatagram(u64 now, const u8 *p, s32 size, const SO::SockAddrIn &from) {
    if (from.port != SERVER_PORT || !IsExpectedServer(from.addr))
        return false;

    // Both protocols keep their version in byte 0: NAT-PMP is version 0, PCP version 2.
    if (size > 0 && p[PMP_OFF_VERSION] == PMP_VERSION)
        return HandleNatPmp(now, p, size, from.addr);
    if (!AcceptsPcpAnswer())
        return false;

    // ANNOUNCE (RFC 6887 section 14.1): the router is (back) up, e.g. after a restart, so requests
    // sent while it was down are lost. The request in flight gets one fresh set of attempts per
    // transaction, resent no sooner than ANNOUNCE_RESEND_MS after the last send: further ANNOUNCEs
    // must not keep a transaction alive or speed it up. Checked before the length test below,
    // which would take this 24 byte message for a NAT-PMP / other version answer.
    if (IsValidLength(size) && p[PCP_OFF_VERSION] == PCP_VERSION && p[PCP_OFF_OPCODE] == (RESPONSE_BIT | OPCODE_ANNOUNCE)) {
        if (!ctx.pmpRound && ctx.sendOk != 0 && !ctx.announceUsed) {
            ctx.announceUsed = true;
            ctx.attempt = 0;
            const u64 soonest = ctx.lastSendAt + MsToTicks(ANNOUNCE_RESEND_MS);
            ctx.rtoDeadline = now > soonest ? now : soonest;
        }
        return false;
    }

    // A different PCP version only names the reason if this transaction times out.
    // A broken version-2 message is simply invalid; only another version number counts as a hint.
    if (size < MAP_SIZE || p[PCP_OFF_VERSION] != PCP_VERSION) {
        if (size >= 4 && p[PCP_OFF_VERSION] != PCP_VERSION && (p[PCP_OFF_OPCODE] & RESPONSE_BIT) != 0)
            ctx.otherVersionSeen = true;
        return false;
    }

    // Nothing in it is trusted or recorded before it is valid and for exactly our mapping.
    if (!IsOurMapResponse(p, size))
        return false;

    if (ctx.op != OP_DELETE && RestartIfNetworkChanged(now, from.addr, 0))
        return true;

    const u32 result = p[PCP_OFF_RESULT];
    const u32 lifetime = ReadU32(p + PCP_OFF_LIFETIME);
    const u32 epoch = ReadU32(p + PCP_OFF_EPOCH);
    // A discarded DELETE acknowledgment must not change the epoch of a renewal.
    if (result != 0) {
        RecordEpoch(now, epoch, PROTO_PCP);
        ctx.pcpResult = static_cast<s32>(result);
        OnServerError(now, from.addr, result, lifetime);
        return true;
    }

    const u16 externalPort = ReadU16(p + PCP_OFF_EXTERNAL_PORT);

    if (ctx.op == OP_DELETE) {
        if (lifetime != 0)
            return false;  // late answer to an earlier MAP
        ctx.pcpResult = 0;
        FinishRelease(true);
        return true;
    }
    if (lifetime == 0 || externalPort == 0)
        return false;  // late answer to an earlier delete, or nothing assigned

    ctx.pcpResult = 0;
    RecordEpoch(now, epoch, PROTO_PCP);  // a grant renews the mapping anyway
    OnMapped(now, from.addr, lifetime, externalPort, p + PCP_OFF_EXTERNAL_ADDR);
    return true;
}

// ---------------------------------------------------------------------------------------------
// Transaction: receive, time out, (re)send. Per tick at most MAX_RX_PER_TICK polls + receives
// and one send.
// ---------------------------------------------------------------------------------------------

// One datagram into sRx without waiting: its size, or -1 if nothing (more) can be read now.
static s32 ReadDatagram(SO::SockAddrIn &from) {
    SO::PollFD pfd;
    pfd.fd = ctx.sock;
    pfd.events = SO::POLLRDNORM;
    pfd.revents = 0;
    const s32 ready = SO::Poll(&pfd, 1, 0);
    if (ready < 0) {
        if (Classify(ready) != SOC_AGAIN)
            RecordSoError(ready);
        return -1;
    }
    if (ready == 0)
        return -1;
    if ((pfd.revents & (SO::POLLERR | SO::POLLHUP | SO::POLLNVAL)) != 0) {
        ctx.sockNeedsCheck = true;
        return -1;
    }
    if ((pfd.revents & SO::POLLRDNORM) == 0)
        return -1;

    from = MakeAddr(0, 0);
    from.family = 0;
    const s32 size = SO::RecvFrom(ctx.sock, sRx, sizeof(sRx), SO::RECV_FLAGS, &from);
    if (size < 0) {
        // SO_EAGAIN after a positive poll: the datagram is not there after all. Not an error.
        if (Classify(size) != SOC_AGAIN)
            RecordSoError(size);
        return -1;
    }
    return size;
}

static bool ReceiveAnswers(u64 now, bool &batchFull) {
    for (u32 i = 0; i < MAX_RX_PER_TICK; ++i) {
        SO::SockAddrIn from;
        const s32 size = ReadDatagram(from);
        if (size < 0)
            return false;
        if (HandleDatagram(now, sRx, size, from))
            return true;
    }
    batchFull = true;
    return false;
}

// Before the first request of a transaction: whatever still waits in the socket belongs to an
// earlier request (a duplicate answer to a retransmission, a late delete confirmation). Read as
// the answer to the new request, it would put every later transaction one answer behind.
static void DrainSocket() {
    u32 dropped = 0;
    SO::SockAddrIn from;
    while (dropped < DRAIN_MAX && ReadDatagram(from) >= 0) ++dropped;
    if (dropped != 0) {
        PCP_LOG("PCP: %u stale datagram(s) dropped before the first request\n", dropped);
    }
}

// Earliest time for a request the router asked for: MIN_RENEW_DELAY_SEC after the start of the
// last transaction, so a router that keeps sending messages cannot make us flood it, and never
// inside a wait time from a refusal.
static u64 SoonestRequest(u64 now) {
    const u64 soonest = ctx.txStartedAt + SecToTicks(MIN_RENEW_DELAY_SEC);
    return AfterServerWait(now > soonest ? now : soonest);
}

// Moves a deadline forward to the soonest allowed request.
static void BringForward(u64 &deadline, u64 now) {
    const u64 soonest = SoonestRequest(now);
    if (soonest < deadline)
        deadline = soonest;
}

// A MAP response that grants a mapping.
static bool IsGrant(const u8 *p) {
    return p[PCP_OFF_RESULT] == 0 && ReadU32(p + PCP_OFF_LIFETIME) != 0 && ReadU16(p + PCP_OFF_EXTERNAL_PORT) != 0;
}

// ANNOUNCE (RFC 6887 section 14.1): the router restarted, or (FRITZ!Box) port sharing was
// switched on or off.
static void OnAnnounce(u64 now, u32 from, u32 epoch) {
    if (ctx.active && !ctx.leasePmp)
        RecordEpoch(now, epoch, PROTO_PCP);  // flag and log a restart; the request follows anyway
    // A refusal from before the change says nothing about the router now.
    ctx.serverWaitUntil = 0;
    PCP_LOG("PCP: router %u.%u.%u.%u sent ANNOUNCE, asking again\n", PCP_IP4(from));
}

// An unrequested MAP response for our mapping while we hold one. true: it contradicts what we
// hold (error, lifetime 0, other external port or address, or an epoch showing a restart).
// Records the response's epoch.
static bool ContradictsMapping(u64 now, const u8 *p) {
    const u32 result = p[PCP_OFF_RESULT];
    const bool sameMapping =
      result == 0 && ReadU32(p + PCP_OFF_LIFETIME) != 0 && ReadU16(p + PCP_OFF_EXTERNAL_PORT) == ctx.externalPort && memcmp(p + PCP_OFF_EXTERNAL_ADDR, ctx.externalAddr, ADDR_SIZE) == 0;
    const bool restarted = RecordEpoch(now, ReadU32(p + PCP_OFF_EPOCH), PROTO_PCP);
    if (sameMapping && !restarted)
        return false;  // a late duplicate
    if (result != 0 && static_cast<s32>(result) == ctx.rejectResult && !restarted)
        return false;  // the refusal we already acted on, once more
    return true;
}

// RFC 6886 sections 3.2, 3.6 and 3.7. Address responses provide the WAN address
// missing in a MAP reply. They never extend the lease or grant a mapping.
static void NatPmpAddress(u64 now, const u8 *p, s32 size) {
    if (size != PMP_ADDRESS_RESPONSE_SIZE || p[PMP_OFF_OPCODE] != (RESPONSE_BIT | PMP_ADDRESS) || ReadU16(p + PMP_OFF_RESULT) != 0)
        return;
    const u32 ip = ReadU32(p + PMP_OFF_RSP_EXTERNAL_IP);
    if (ip != 0 && !IsUnicast(ip))
        return;
    if (RecordEpoch(now, ReadU32(p + PMP_OFF_EPOCH), PROTO_NATPMP)) {
        ctx.restartPort = ctx.externalPort;
        ctx.restartGateway = ctx.gateway;
        AddDeleteTarget(ctx.gateway, PROTO_NATPMP);
        DropMapping();
        // Spread clients over 0..5 s. A second notification cannot re-arm this delay.
        u32 seed = static_cast<u32>(now) ^ ctx.localIp ^ ctx.serno;
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        ctx.state = STATE_BACKOFF;
        ctx.error = ERR_LEASE_LOST;
        ctx.serverWaitUntil = 0;
        ctx.retryAt = now + MsToTicks(seed % 5001);
        return;
    }
    if (ip == 0)
        return;  // the gateway has no WAN address yet
    if (ctx.externalIp != 0 && ctx.externalIp != ip)
        BringForward(ctx.renewAt, now);
    ctx.externalIp = ip;
    WriteU32(ctx.externalAddr + V4_MAPPED_IPV4, ip);
    ctx.flags &= ~(FLAG_EXT_ADDR_UNKNOWN | FLAG_EXT_ADDR_NOT_PUBLIC);
    if (IsNotPublic(ip))
        ctx.flags |= FLAG_EXT_ADDR_NOT_PUBLIC;
}

// Every IP_CHECK_SEC on an active lease, both protocols. Without it a new DHCP address would only
// be noticed at the next renewal: up to half a lease, an hour with 7200 s, while the status still
// shows the mapping of the old address. SOGetHostID 0 keeps the lease (RestartIfNetworkChanged).
// One SOGetHostID call each time; nothing is sent unless the address really changed.
static void CheckLocalIp(u64 now) {
    if (now < ctx.ipCheckAt)
        return;
    ctx.ipCheckAt = now + SecToTicks(IP_CHECK_SEC);
    RestartIfNetworkChanged(now, ctx.gateway, 0);
}

// One unicast address check per minute on a long NAT-PMP lease. On systems
// without multicast this still gives us an epoch sample before the next renewal.
static void CheckNatPmp(u64 now) {
    if (!ctx.leasePmp || now < ctx.pmpCheckAt)
        return;
    ctx.pmpCheckAt = now + SecToTicks(PMP_CHECK_SEC);
    const u32 gw = NatPmpGateway();
    if (RestartIfNetworkChanged(now, ctx.gateway, gw) || gw == 0)
        return;
    if (CheckSocket() != SOCK_OURS)
        return;
    const SO::SockAddrIn to = MakeAddr(gw, SERVER_PORT);
    sTx[PMP_OFF_VERSION] = PMP_VERSION;
    sTx[PMP_OFF_OPCODE] = PMP_ADDRESS;
    const s32 ret = SO::SendTo(ctx.sock, sTx, PMP_ADDRESS_REQUEST_SIZE, 0, &to);
    if (ret < 0)
        RecordSoError(ret);
}

// STATE_ACTIVE and STATE_BACKOFF, once per LISTEN_INTERVAL_MS: reads what the router sends on its
// own. true: ask the router again now. Its answer to that request is what counts; the normal
// code handles it.
//   ACTIVE:  ANNOUNCE, or a MAP response that contradicts our mapping (section 14.2, e.g. the
//            FRITZ!Box sends NOT_AUTHORIZED with lifetime 0 when port sharing is withdrawn).
//   BACKOFF: ANNOUNCE, or a late grant from a server whose MAP timed out: it holds a mapping,
//            which the new MAP picks up. Refusals here are late duplicates of the failure that
//            led here; reacting to them would ask a refusing router again every few seconds.
static bool Listen(u64 now) {
    if (now < ctx.listenAt)
        return false;
    ctx.listenAt = now + MsToTicks(LISTEN_INTERVAL_MS);
    const bool nobodyToListenTo = ctx.gateway == 0 && ctx.deleteTargetCount == 0;
    if (nobodyToListenTo || CheckSocket() != SOCK_OURS)
        return false;  // if the socket is not ours, the next request sorts it out

    bool askAgain = false;
    for (u32 i = 0; i < MAX_RX_PER_TICK; ++i) {
        SO::SockAddrIn from;
        const s32 size = ReadDatagram(from);
        if (size < 0)
            break;
        const u8 *p = sRx;

        const bool fromGateway = from.addr == ctx.gateway && ctx.gateway != 0;
        if (PCP_ENABLE_NATPMP && size > 0 && p[PMP_OFF_VERSION] == PMP_VERSION && from.port == SERVER_PORT) {
            if (fromGateway && ctx.active && ctx.leasePmp) {
                NatPmpAddress(now, p, size);
            } else if (!ctx.active && IsDeleteTarget(from.addr, PROTO_NATPMP) && IsNatPmpMap(p, size) && ReadU16(p + PMP_OFF_RESULT) == 0 && ReadU16(p + PMP_OFF_RSP_EXTERNAL_PORT) != 0
              && ReadU32(p + PMP_OFF_RSP_LIFETIME) != 0) {
                askAgain = true;  // late grant after a timeout: verify it with a fresh request
            }
            if (ctx.state == STATE_BACKOFF && ctx.restartPort != 0)
                break;  // NatPmpAddress saw a restart: the spread delay must not be cut short
            continue;
        }
        const bool fromDeleteTarget = !ctx.active && IsDeleteTarget(from.addr, PROTO_PCP);
        if (from.port != SERVER_PORT || (!fromGateway && !fromDeleteTarget))
            continue;
        if (!IsValidLength(size) || p[PCP_OFF_VERSION] != PCP_VERSION || (p[PCP_OFF_OPCODE] & RESPONSE_BIT) == 0)
            continue;

        if (p[PCP_OFF_OPCODE] == (RESPONSE_BIT | OPCODE_ANNOUNCE)) {
            OnAnnounce(now, from.addr, ReadU32(p + PCP_OFF_EPOCH));
            askAgain = true;
            continue;
        }
        if (ctx.active && ctx.leasePmp)
            continue;  // a delayed PCP MAP cannot overwrite a NAT-PMP lease
        if (!IsOurMapResponse(p, size))
            continue;

        if (!ctx.active) {
            if (fromDeleteTarget && IsGrant(p)) {
                PCP_LOG("PCP: late grant from router %u.%u.%u.%u, asking again\n", PCP_IP4(from.addr));
                askAgain = true;
            }
        } else if (ContradictsMapping(now, p)) {
            PCP_LOG("PCP: router %u.%u.%u.%u sent an unrequested MAP response (result %u, %s), asking again\n", PCP_IP4(from.addr), p[PCP_OFF_RESULT], GetResultName(p[PCP_OFF_RESULT]));
            askAgain = true;
        }
    }
    return askAgain;
}

static void TransactionTimedOut(u64 now) {
    if (ctx.op == OP_MAP && ctx.candidateIdx + 1 < ctx.candidateCount) {
        // Next guess. Late answers of the earlier ones are still accepted.
        ++ctx.candidateIdx;
        ctx.attempt = 0;
        ctx.rtoDeadline = now;
        return;
    }
    const bool noSend = ctx.pmpRound ? !ctx.pmpSent : ctx.sendOk == 0;
    const Error error = noSend ? ERR_SEND : (ctx.otherVersionSeen && !ctx.pmpRound ? ERR_NO_PCP_V2 : ERR_NO_RESPONSE);
    FailTransaction(now, error, 0);
}

static void TickTransaction(u64 now) {
    if (ctx.op == OP_MAP && ctx.candidateCount == 0) {
        // First tick of a MAP attempt: find the PCP server. Nothing is sent before.
        if (!ResolveGateway())
            EnterBackoffProgressive(now, ERR_NO_GATEWAY);
        return;
    }

    bool later;
    const Error sockError = EnsureSocket(later);
    if (sockError != ERR_NONE) {
        // A passing condition: ask again on the next ticks, but not for ever.
        if (later && ++ctx.sockWait <= MAX_SOCK_WAIT_TICKS)
            return;
        FailTransaction(now, sockError, 0);
        return;
    }
    ctx.sockWait = 0;
    if (!ctx.drained) {
        ctx.drained = true;
        DrainSocket();
    }

    bool batchFull = false;
    if (ctx.sendOk != 0 && ReceiveAnswers(now, batchFull))
        return;
    if (now < ctx.rtoDeadline)
        return;
    if (ctx.op != OP_DELETE && !ctx.pmpRound && !ctx.leasePmp && RestartIfNetworkChanged(now, CurrentTarget(), 0))
        return;
    // A queued reply above still counts. A new renewal sent after expiry
    // would be orphaned when Tick() retires the transaction below.
    if (ctx.op == OP_RENEW && now >= ctx.expiresAt)
        return;

    // A reply may be queued behind the two unrelated packets we just read.
    // Avoid dating that reply from a newer send. Bound the delay under load.
    const bool natPmpNow = ctx.step == STEP_SEND_NATPMP;  // the v0/E1 asks for it right away
    if (batchFull && !ctx.retryDeferred && !natPmpNow) {
        ctx.retryDeferred = true;
        return;
    }
    ctx.retryDeferred = false;

    // Reading just found the socket broken (POLLNVAL, ...): look at it on the next tick instead of
    // wasting an attempt on it now. Limited, so a socket that keeps saying so cannot stall the
    // transaction; after that a failed send counts as usual.
    if (ctx.sockNeedsCheck && ctx.sockSkips < MAX_SOCK_SKIPS) {
        ++ctx.sockSkips;
        return;
    }

    const bool pmpDelete = ctx.op == OP_DELETE && ctx.leasePmp;
    const Proto proto = (pmpDelete || natPmpNow) ? PROTO_NATPMP : PROTO_PCP;
    const Retry &retry = pmpDelete ? PMP_DELETE_RETRY : (ctx.pmpRound ? PMP_RETRY : RETRY[ctx.op]);
    // The NAT-PMP send of a round belongs to the PCP attempt that triggered it: not counted.
    if (!natPmpNow && ctx.attempt >= retry.attempts) {
        TransactionTimedOut(now);
        return;
    }

    const u32 target = CurrentTarget();
    if (proto == PROTO_NATPMP || ctx.pmpRound || ctx.leasePmp) {
        // NAT-PMP only ever goes to the verified default gateway of the current address.
        const u32 gateway = NatPmpGateway();
        if (ctx.op != OP_DELETE && RestartIfNetworkChanged(now, target, gateway))
            return;
        if (proto == PROTO_NATPMP && gateway != target) {
            FailTransaction(now, ERR_NO_GATEWAY, 0);
            return;
        }
    }

    // One PCP send plus at most one negotiated NAT-PMP send per round. Without
    // an E1 the next attempt is again PCP. A failed send consumes its slot.
    if (!natPmpNow)
        ++ctx.attempt;
    ctx.step = STEP_NONE;
    const s32 ret = SendRequest(ctx.op, target, proto);
    if (ret < 0) {
        RecordSoError(ret);
    } else {
        ++ctx.sendOk;
        ctx.lastSendAt = now;
        if (proto == PROTO_NATPMP) {
            ctx.pmpSent = true;
            ctx.pmpSentAt = now;
        } else {
            if (ctx.op != OP_DELETE)
                ctx.step = STEP_AWAIT_VERSION;
            ctx.pcpSentAt = now;
            if (ctx.op == OP_MAP) {
                ctx.sentMask |= 1u << ctx.candidateIdx;
                ctx.candidateSentAt[ctx.candidateIdx] = now;
            }
        }
    }
    const u32 rtoMs = retry.firstMs << (ctx.attempt - 1);  // attempt >= 1 here
    ctx.rtoDeadline = now + MsToTicks(rtoMs);
}

// ---------------------------------------------------------------------------------------------
// Public
// ---------------------------------------------------------------------------------------------

void Tick() {
    if (!TryEnter())
        return;

    const u64 now = Now();
    if (ctx.lastTick != 0 && now - ctx.lastTick > MsToTicks(TICK_GAP_MS))
        ctx.sockNeedsCheck = true;
    ctx.lastTick = now;

    if (sPendingSessionLost) {
        sPendingSessionLost = false;
        const bool hadMapping = ctx.active;
        ForgetSession();
        if (hadMapping)
            ctx.flags |= FLAG_RELEASE_UNCONFIRMED;
    }

    if (sSessionGuard && !sSessionOpen) {
        // After DWC_ShutdownFriendsMatch the game may still call DWC_ProcessFriendsMatch. A mapping
        // made now would never be deleted, so nothing starts before the next DWC_InitFriendsMatch.
        Publish();
        Leave();
        return;
    }

    const bool enabled = sEnableRequest;
    if (!ctx.fatal) {
        switch (ctx.state) {
            case STATE_DISABLED:
                if (enabled)
                    ctx.state = STATE_IDLE;
                break;
            case STATE_IDLE:
                if (enabled)
                    Begin(now);
                else
                    ctx.state = STATE_DISABLED;
                break;
            case STATE_BACKOFF:
                if (!enabled) {
                    BestEffortDelete();  // MAPs that never got an answer may have left a mapping
                    ctx.state = STATE_DISABLED;
                    break;
                }
                if (Listen(now))
                    BringForward(ctx.retryAt, now);
                if (now >= ctx.retryAt)
                    Begin(now);
                break;
            case STATE_PROBING:
                if (enabled) {
                    TickTransaction(now);
                } else {
                    BestEffortDelete();
                    DropMapping();
                    ctx.state = STATE_DISABLED;
                }
                break;
            case STATE_ACTIVE:
                if (!enabled) {
                    StartTransaction(OP_DELETE, now);
                    break;
                }
                if (Listen(now))
                    BringForward(ctx.renewAt, now);
                if (ctx.state != STATE_ACTIVE)
                    break;
                if (now >= ctx.renewAt) {
                    StartRenew(now);
                    break;
                }
                CheckLocalIp(now);
                if (ctx.state == STATE_ACTIVE)
                    CheckNatPmp(now);
                break;
            case STATE_RENEWING:
                if (enabled)
                    TickTransaction(now);
                else
                    StartTransaction(OP_DELETE, now);
                break;
            case STATE_RELEASING:
                TickTransaction(now);
                break;
        }

        // The lease counts, not the state: the mapping ends when the router lets it run out, also
        // during an unanswered renewal or after a pause without ticks. Checked after the switch,
        // so the transaction above could still read an answer that was already waiting.
        if (ctx.active && now >= ctx.expiresAt && ctx.state != STATE_RELEASING)
            LeaseExpired(now);
    }

    Publish();
    Leave();
}

void OnSessionStart() {
    sSessionOpen = true;
    // Whatever an earlier session left behind (no OnSessionEnd, e.g. after an error) is forgotten
    // on the next tick, so the new session starts with a fresh MAP.
    sPendingSessionLost = true;
    PCP_LOG("PCP: session start\n");
}

void EnableSessionGuard() {
    sSessionGuard = true;
}

void OnSessionEnd() {
    sSessionOpen = false;  // before TryEnter: also holds if the delete has to be skipped below
    if (!TryEnter()) {
        sPendingSessionLost = true;
        return;
    }
    ctx.sockNeedsCheck = true;  // never trust the remembered descriptor here without a look
    BestEffortDelete();  // decides itself whether anything may be mapped
    if (CheckSocket() == SOCK_OURS) {
        const s32 ret = SO::Close(ctx.sock);
        if (ret >= 0 || Classify(ret) == SOC_GONE) {
            ctx.sock = -1;
        } else {
            // Closing failed: the socket may still hold our port. Keep the number; the next session
            // looks at it first and reuses it if it is still ours (instead of failing on its own port).
            ctx.soError = ret;
            PCP_LOG("PCP: closing socket %d failed (%d), kept for the next session\n", ctx.sock, ret);
        }
    }
    ForgetSession();
    PCP_LOG("PCP: session end\n");
    Publish();
    Leave();
}

void OnSessionLost() {
    if (!TryEnter()) {
        sPendingSessionLost = true;
        return;
    }
    const bool hadMapping = ctx.active;
    ForgetSession();
    if (hadMapping)
        ctx.flags |= FLAG_RELEASE_UNCONFIRMED;
    Publish();
    Leave();
}

void SetEnabled(bool enabled) {
    sEnableRequest = enabled;
}

bool IsEnabled() {
    return sEnableRequest;
}

void SetGatewayOverride(u32 ipv4) {
    sGatewayOverride = ipv4;
}

void GetStatus(Status &out) {
    const int irq = OS::DisableInterrupts();
    const bool valid = sHavePublished;
    out = sPublished;
    const u64 expiresAt = sPublishedExpiresAt;
    OS::RestoreInterrupts(irq);

    if (!valid) {  // no tick yet
        memset(&out, 0, sizeof(out));
        out.state = sEnableRequest ? STATE_IDLE : STATE_DISABLED;
        out.pcpResult = -1;
        return;
    }
    const u64 now = Now();
    if (out.active && expiresAt <= now) {
        // Ran out since the last tick (e.g. ticks paused): no longer shown as active.
        out.active = false;
        out.flags &= ~FLAG_NAT_PMP;
        out.externalPort = 0;
        out.externalIp = 0;
        out.lifetime = 0;
    }
    if (out.active)
        out.secondsLeft = static_cast<u32>((expiresAt - now) / static_cast<u64>(OS::GetTimerClock()));
}

void GetUiStatus(UiStatus &out) {
    Status s;
    GetStatus(s);
    out.error = s.error;
    out.flags = s.flags;
    out.result = 0;
    if (s.active)
        out.state = UI_ACTIVE;
    else if (s.state == STATE_DISABLED && !sEnableRequest)
        out.state = UI_OFF;
    else if (s.error == ERR_SERVER_RESULT && s.rejectResult > 0) {
        out.state = UI_REJECTED;
        out.result = s.rejectResult;
    } else if (s.error == ERR_NO_RESPONSE || s.error == ERR_NO_PCP_V2)
        out.state = UI_NO_SERVER;
    else if (s.error != ERR_NONE)
        out.state = UI_FAILED;
    else
        out.state = UI_NEGOTIATING;
}

const char *GetResultName(s32 pcpResult) {
    // RFC 6887 section 7.4.
    static const char *const NAMES[] = {
        "SUCCESS",
        "UNSUPP_VERSION",
        "NOT_AUTHORIZED",
        "MALFORMED_REQUEST",
        "UNSUPP_OPCODE",
        "UNSUPP_OPTION",
        "MALFORMED_OPTION",
        "NETWORK_FAILURE",
        "NO_RESOURCES",
        "UNSUPP_PROTOCOL",
        "USER_EX_QUOTA",
        "CANNOT_PROVIDE_EXTERNAL",
        "ADDRESS_MISMATCH",
        "EXCESSIVE_REMOTE_PEERS",
    };
    if (pcpResult < 0)
        return "NO_RESULT";
    if (pcpResult >= static_cast<s32>(sizeof(NAMES) / sizeof(NAMES[0])))
        return "UNKNOWN";
    return NAMES[pcpResult];
}

const char *GetUiProtocolName(const UiStatus &ui) {
    const bool natPmp = (ui.state == UI_ACTIVE && (ui.flags & FLAG_NAT_PMP) != 0) || (ui.state == UI_REJECTED && (ui.flags & FLAG_NAT_PMP_ERROR) != 0);
    return natPmp ? "NAT-PMP" : "PCP";
}

const char *GetUiResultName(const UiStatus &ui) {
    return (ui.flags & FLAG_NAT_PMP_ERROR) != 0 ? GetNatPmpResultName(ui.result) : GetResultName(ui.result);
}

const char *GetNatPmpResultName(s32 result) {
    static const char *const names[] = {"SUCCESS", "UNSUPPORTED_VERSION", "NOT_AUTHORIZED", "NETWORK_FAILURE", "OUT_OF_RESOURCES", "UNSUPPORTED_OPCODE"};
    if (result < 0)
        return "NO_RESULT";
    if (result >= static_cast<s32>(sizeof(names) / sizeof(names[0])))
        return "UNKNOWN";
    return names[result];
}

void ReportHookFailure() {
    ctx.fatal = true;
    ctx.error = ERR_HOOK;
    ctx.state = STATE_DISABLED;
    Publish();
}

}  // namespace PCP
}  // namespace Network
}  // namespace Pulsar
