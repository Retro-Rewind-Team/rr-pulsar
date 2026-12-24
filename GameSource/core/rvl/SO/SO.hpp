#ifndef _SO_
#define _SO_
#include <types.hpp>

enum SOProtocolFamily {
    SO_PF_INET = 2
};

enum SOSocketType {
    SO_SOCK_DGRAM = 2
};

enum SOPollEvent {
    SO_POLLRDNORM = 0x1
};

enum SOConfigOption {
    SO_SOL_CONFIG = 0xfffe,
    SO_CONFIG_ROUTE_TABLE = 0x4006
};

struct SOSockAddrIn {
    u8 len;
    u8 family;
    u16 port;
    u32 addr;
};
size_assert(SOSockAddrIn, 0x8);

struct SOPollFD {
    s32 fd;
    s32 events;
    s32 revents;
};
size_assert(SOPollFD, 0xc);

struct SORouteEntry {
    u32 destination;
    u32 netmask;
    u32 gateway;
    u32 flags;
    u32 unknown_0x10[2];
};
size_assert(SORouteEntry, 0x18);

extern "C" {
s32 SOSocket(s32 protocolFamily, s32 type, s32 protocol);
s32 SOClose(s32 socket);
s32 SOBind(s32 socket, const SOSockAddrIn *address);
s32 SOSendTo(s32 socket, const void *buffer, s32 length, s32 flags, const SOSockAddrIn *to);
s32 SORecvFrom(s32 socket, void *buffer, s32 length, s32 flags, SOSockAddrIn *from);
s32 SOPoll(SOPollFD *fds, u32 count, s64 timeout);
u32 SOGetHostID();
s32 SOGetInterfaceOpt(void *iface, s32 level, s32 option, void *value, s32 *length);
}

#endif
