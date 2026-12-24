#ifndef _PUL_RACELINK_
#define _PUL_RACELINK_

#include <kamek.hpp>
#include <Network/RacePacer.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>

namespace Pulsar {
namespace Network {
namespace RaceLink {

// All of these are for the network thread only.
bool HasNewFrame();  // false: this pass has nothing to send
bool TakeUrgent();  // true once per local event that others should see soon
bool Send(RKNet::Controller &controller, u32 aid, RaceTrailer &trailer);

}  // namespace RaceLink

void OnRaceTrailer(u32 aid, const RaceTrailer &trailer);  // RacePacing.cpp
float GetLiveLatency(u32 aid);  // one way in ms, 0 if unknown

}  // namespace Network
}  // namespace Pulsar

#endif
