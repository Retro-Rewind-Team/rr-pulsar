#ifndef _PUL_RACE_SEND_RATE_
#define _PUL_RACE_SEND_RATE_

#include <kamek.hpp>

namespace Pulsar {
namespace Network {

// How far this console's network loop is behind the packets of the room: 0 keeps up, 1 sends half as many, 2 a quarter
u32 GetLoopSlowness();
// The same for another console, as it reported in its race header (see RemoteKarts.cpp)
void SetConsoleSlowness(u8 aid, u32 slowness);

}  // namespace Network
}  // namespace Pulsar

#endif
