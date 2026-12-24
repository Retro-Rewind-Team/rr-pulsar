#include <Network/RaceSocket.hpp>
#include <core/GS/GT2/GT2.hpp>
#include <core/rvl/OS/OS.hpp>

extern "C" {
int GSIRecvFrom(int fd, void *buffer, int length, int flags, void *from, int *fromLength);  // always passes DONTWAIT
int GSISendTo(int fd, const void *buffer, int length, int flags, const void *to, int toLength);
int GOAGetLastError(int fd);
int CanReceiveOnSocket(int fd);
int CanSendOnSocket(int fd);
BOOL SetReceiveBufferSize(int fd, int size);
void DWCi_GT2SocketErrorCallback(GT2::Socket *socket);
}

namespace Pulsar {
namespace Network {
namespace RaceSocket {

enum SocketError {
    ERROR_WOULD_BLOCK = -6,
    ERROR_IPC_QUEUE_FULL = -8,
    ERROR_CONNECTION_RESET = -15,
    ERROR_IPC_HEAP_FULL = -22,
    ERROR_HOST_UNREACHABLE = -23,
    ERROR_MESSAGE_SIZE = -35,
    ERROR_NETWORK_DOWN = -38,
    ERROR_NETWORK_UNREACHABLE = -40,
    ERROR_NO_BUFFERS = -42,
    ERROR_NO_MEMORY = -49
};

struct SocketAddress {
    u8 length;
    u8 family;
    u16 port;
    u32 ip;
};
size_assert(SocketAddress, 0x8);

static const int RECV_LENGTH = 0x5E0;  // 32 byte multiple above the largest unfragmented datagram (1472)
static const u32 RECV_BUDGET_MS = 50;  // stock is 1000
static const u32 RECV_MAX_DATAGRAMS = 64;
static const u32 RECV_MAX_PEER_ERRORS = 8;
static const int RECV_BUFFER_SIZE = 0x4000;  // 70 race packets, IOS starts with half of it and drops the newest
static const u32 FAILURE_LIMIT_MS = 5000;
static const u32 FAILURE_GAP_MS = 2000;

// OS::MillisecondsToTicks uses the bus clock, which is 4 times the timer clock
static u64 ToTicks(u32 milliseconds) {
    return milliseconds * (OS::GetTimerClock() / 1000);
}

// Time since the first failure of an uninterrupted run of failures.
struct FailureRun {
    u64 start;
    u64 last;

    void Reset() {
        this->last = 0;
    }

    bool AddFailure(u64 now) {
        if (this->last == 0 || now - this->last > ToTicks(FAILURE_GAP_MS))
            this->start = now;
        this->last = now;
        return now - this->start >= ToTicks(FAILURE_LIMIT_MS);
    }
};

static u8 sRecvBuffer[RECV_LENGTH] __attribute__((aligned(32)));
static SocketAddress sRecvFrom;
static int sRecvLength = -1;
static int sRecvError = 0;
static bool sIsDraining = false;
static u64 sDrainStart = 0;
static u32 sDrainCount = 0;
static FailureRun sRecvFailures;

static int sSendError = 0;
static u32 sRefusedSends = 0;
static bool sIsRacing = false;
static bool sIsBufferSet = false;
static FailureRun sSendFailures;

#if RR_NET_PROBE

struct ProbeTimes {
    u32 count;
    u32 totalMicros;
    u32 maxMicros;
    u32 histogram[8];  // <0.1 <0.2 <0.4 <0.8 <1.6 <5 <50 >=50 ms
};

struct ProbeError {
    s32 code;
    u32 count;
};

struct ProbePeer {
    u32 ip;
    u32 port;
    u32 lastMs;
    u32 maxGapMs;
};

struct NetProbe {
    u32 magic;  // 'RRNP'
    u32 size;
    ProbeTimes recv;  // includes the empty call that ends each drain
    ProbeTimes send;
    ProbeTimes loop;  // time between two drains
    u32 datagrams;
    u32 drainDatagrams;
    u32 maxDrainDatagrams;
    u32 budgetHits;
    ProbeError errors[8];
    ProbePeer peers[12];
};
static NetProbe sNetProbe = {'RRNP', sizeof(NetProbe)};

static void ProbeTime(ProbeTimes &times, u64 ticks) {
    static const u32 limits[7] = {100, 200, 400, 800, 1600, 5000, 50000};
    const u32 micros = static_cast<u32>(ticks * 1000 / (OS::GetTimerClock() / 1000));
    u32 bucket = 0;
    while (bucket < 7 && micros >= limits[bucket]) ++bucket;
    ++times.count;
    times.totalMicros += micros;
    if (micros > times.maxMicros)
        times.maxMicros = micros;
    ++times.histogram[bucket];
}

static void ProbeErrorCode(int code) {
    for (u32 i = 0; i < 8; ++i) {
        ProbeError &error = sNetProbe.errors[i];
        if (error.count != 0 && error.code != code)
            continue;
        error.code = code;
        ++error.count;
        return;
    }
}

static void ProbeDrainStart(u64 now) {
    if (sDrainStart != 0 && now - sDrainStart < ToTicks(10000))
        ProbeTime(sNetProbe.loop, now - sDrainStart);
    sNetProbe.drainDatagrams = 0;
}

static void ProbeDatagram(u64 now) {
    ++sNetProbe.datagrams;
    if (++sNetProbe.drainDatagrams > sNetProbe.maxDrainDatagrams)
        sNetProbe.maxDrainDatagrams = sNetProbe.drainDatagrams;

    const u32 nowMs = OS::TicksToMilliseconds(now);
    for (u32 i = 0; i < 12; ++i) {
        ProbePeer &peer = sNetProbe.peers[i];
        if (peer.ip == 0) {
            peer.ip = sRecvFrom.ip;
            peer.port = sRecvFrom.port;
        } else if (peer.ip != sRecvFrom.ip || peer.port != sRecvFrom.port) {
            continue;
        } else {
            const u32 gap = nowMs - peer.lastMs;
            // longer gaps are a new session
            if (gap < 10000 && gap > peer.maxGapMs)
                peer.maxGapMs = gap;
        }
        peer.lastMs = nowMs;
        return;
    }
}

#define NET_PROBE(call) call
#else
#define NET_PROBE(call)
#endif

u32 TakeRefusedSends() {
    const u32 count = sRefusedSends;
    sRefusedSends = 0;
    return count;
}

void SetRacing(bool isRacing) {
    if (isRacing && !sIsRacing)
        sIsBufferSet = false;
    sIsRacing = isRacing;
}

// The GP login code owns a second GT2 socket, which keeps the stock behaviour.
static bool IsMatchSocket(const GT2::Socket *socket) {
    return socket->socketErrorcb == reinterpret_cast<GT2::SocketErrorCallback>(DWCi_GT2SocketErrorCallback);
}

static bool IsTransientError(int error) {
    switch (error) {
        case ERROR_WOULD_BLOCK:
        case ERROR_NO_BUFFERS:
        case ERROR_NO_MEMORY:
        case ERROR_NETWORK_DOWN:
        case ERROR_NETWORK_UNREACHABLE:
        case ERROR_IPC_QUEUE_FULL:
        case ERROR_IPC_HEAP_FULL:
            return true;
    }
    return false;
}

// Errors GT2 already handles without closing the socket.
static bool IsPeerError(int error) {
    return error == ERROR_CONNECTION_RESET || error == ERROR_HOST_UNREACHABLE || error == ERROR_MESSAGE_SIZE;
}

// These calls get the GT2 socket instead of its descriptor.
kmWrite32(0x8010d0f8, 0x7f03c378);  // mr r3, r24
kmWrite32(0x8010cf18, 0x7f03c378);  // mr r3, r24
kmWrite32(0x8010cf34, 0x7f03c378);  // mr r3, r24
kmWrite32(0x8010e500, 0x7fa3eb78);  // mr r3, r29
kmWrite32(0x8010e54c, 0x7fa3eb78);  // mr r3, r29
kmWrite32(0x8010e564, 0x7fa3eb78);  // mr r3, r29

// Receives right away instead of polling first. Returning 0 ends the drain.
static int ReceiveNext(GT2::Socket *socket) {
    if (!IsMatchSocket(socket))
        return CanReceiveOnSocket(socket->socket);

    const u64 start = OS::GetTime();
    if (!sIsDraining || start - sDrainStart > ToTicks(RECV_BUDGET_MS * 4)) {
        NET_PROBE(ProbeDrainStart(start));
        sIsDraining = true;
        sDrainStart = start;
        sDrainCount = 0;
    } else if (sDrainCount >= RECV_MAX_DATAGRAMS || start - sDrainStart >= ToTicks(RECV_BUDGET_MS)) {
        NET_PROBE(++sNetProbe.budgetHits);
        sIsDraining = false;
        return 0;
    }

    if (sIsRacing && !sIsBufferSet) {
        SetReceiveBufferSize(socket->socket, RECV_BUFFER_SIZE);
        sIsBufferSet = true;
    }

    int length;
    int error;
    u32 peerErrors = 0;
    do {
        int fromLength = sizeof(SocketAddress);
        length = GSIRecvFrom(socket->socket, sRecvBuffer, RECV_LENGTH, 0, &sRecvFrom, &fromLength);
        error = length < 0 ? GOAGetLastError(socket->socket) : 0;
        // These come without an address, the game would close the sender of the packet before it
    } while ((error == ERROR_CONNECTION_RESET || error == ERROR_HOST_UNREACHABLE) && ++peerErrors < RECV_MAX_PEER_ERRORS);
    if (error == ERROR_CONNECTION_RESET || error == ERROR_HOST_UNREACHABLE)
        error = ERROR_WOULD_BLOCK;
    const u64 end = OS::GetTime();
    NET_PROBE(ProbeTime(sNetProbe.recv, end - start));

    sRecvLength = length;
    sRecvError = error;
    if (length >= 0) {
        NET_PROBE(ProbeDatagram(end));
        ++sDrainCount;
        sRecvFailures.Reset();
        return 1;
    }
    if (error == ERROR_WOULD_BLOCK) {
        sRecvFailures.Reset();
        sIsDraining = false;
        return 0;
    }
    NET_PROBE(ProbeErrorCode(error));
    if (IsPeerError(error))
        return 1;
    // Stock only sees an error if the poll reports the socket as readable.
    if ((!IsTransientError(error) || sRecvFailures.AddFailure(end)) && CanReceiveOnSocket(socket->socket))
        return 1;
    sIsDraining = false;
    return 0;
}
kmCall(0x8010d0fc, ReceiveNext);

static int GetReceived(GT2::Socket *socket, void *buffer, int length, int flags, SocketAddress *from, int *fromLength) {
    if (!IsMatchSocket(socket))
        return GSIRecvFrom(socket->socket, buffer, length, flags, from, fromLength);
    if (sRecvLength < 0)
        return -1;
    memcpy(buffer, sRecvBuffer, sRecvLength);
    *from = sRecvFrom;
    return sRecvLength;
}
kmCall(0x8010cf24, GetReceived);

static int GetReceiveError(GT2::Socket *socket) {
    return IsMatchSocket(socket) ? sRecvError : GOAGetLastError(socket->socket);
}
kmCall(0x8010cf38, GetReceiveError);

// Always ready on a console, so not worth a call
static int CanSend(GT2::Socket *socket) {
    return IsMatchSocket(socket) ? 1 : CanSendOnSocket(socket->socket);
}
kmCall(0x8010e504, CanSend);

// Returns the error GT2 should see. ERROR_WOULD_BLOCK drops the datagram quietly.
static int FilterSendError(int error, u64 now) {
    if (IsPeerError(error))
        return sIsRacing && error != ERROR_MESSAGE_SIZE ? ERROR_WOULD_BLOCK : error;
    ++sRefusedSends;
    if (error == ERROR_WOULD_BLOCK || error == ERROR_NO_BUFFERS)
        return ERROR_WOULD_BLOCK;
    if (IsTransientError(error) && !sSendFailures.AddFailure(now))
        return ERROR_WOULD_BLOCK;
    return error;
}

static int Send(GT2::Socket *socket, const void *data, int length, int flags, const SocketAddress *to, int toLength) {
    const int fd = socket->socket;
    if (!IsMatchSocket(socket))
        return GSISendTo(fd, data, length, flags, to, toLength);

    const u64 start = OS::GetTime();
    const int ret = GSISendTo(fd, data, length, flags, to, toLength);
    const int error = ret < 0 ? GOAGetLastError(fd) : 0;
    const u64 end = OS::GetTime();
    NET_PROBE(ProbeTime(sNetProbe.send, end - start));
    if (ret >= 0) {
        sSendFailures.Reset();
        return ret;
    }
    NET_PROBE(ProbeErrorCode(error));
    sSendError = FilterSendError(error, end);
    // Stock never reaches the send if the poll fails
    if (sSendError != ERROR_WOULD_BLOCK && !IsPeerError(sSendError) && !CanSendOnSocket(fd))
        sSendError = ERROR_WOULD_BLOCK;
    return -1;
}
kmCall(0x8010e558, Send);

static int GetSendError(GT2::Socket *socket) {
    return IsMatchSocket(socket) ? sSendError : GOAGetLastError(socket->socket);
}
kmCall(0x8010e568, GetSendError);

}  // namespace RaceSocket
}  // namespace Network
}  // namespace Pulsar
