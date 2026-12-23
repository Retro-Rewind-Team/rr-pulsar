#ifndef _PUL_REMOTE_KARTS_
#define _PUL_REMOTE_KARTS_

#include <Network/PacketExpansion.hpp>

namespace Pulsar {
namespace Network {

// Writes how old destAid's packets are when they get here into the race header on its way there. With that number from both sides,
// each console knows how long a packet takes between them (see RemoteKarts.cpp)
void WritePacketAge(PulRH1 &packet, u8 destAid);

// Frames of all races so far, the time before the start included. Never reset, so that it can be compared across races
u32 GetRaceFrames();
// Frames since this race started, 0 before that and outside a race
u32 GetFramesSinceStart();

}  // namespace Network
}  // namespace Pulsar

#endif
