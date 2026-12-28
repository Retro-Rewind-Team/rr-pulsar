#ifndef _KARTNET_
#define _KARTNET_
#include <kamek.hpp>
#include <MarioKartWii/Kart/KartLink.hpp>

namespace Kart {

struct VehicleMovementParams;  // the movement part of a RACEDATA packet

class KartNetReceiver : public Link {
public:
    // Teleports a remote kart to the synced position and resets its up to +Y
    void SetVehicleMovementParams(const VehicleMovementParams &params);  // 8058c0dc
};

}  // namespace Kart

#endif
