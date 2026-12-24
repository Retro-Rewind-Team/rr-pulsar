#ifndef _PULSAR_NETWORK_RACESOCKET_
#define _PULSAR_NETWORK_RACESOCKET_

#include <kamek.hpp>

// 1 = record socket timings into sNetProbe, for test builds only
#ifndef RR_NET_PROBE
#define RR_NET_PROBE 0
#endif

namespace Pulsar {
namespace Network {
namespace RaceSocket {

// Datagrams the console refused to send since the last call. For the network thread only.
u32 TakeRefusedSends();

// During a race an unreachable peer only loses packets, the game's own timeout decides when it's gone.
void SetRacing(bool isRacing);

}  // namespace RaceSocket
}  // namespace Network
}  // namespace Pulsar

#endif
