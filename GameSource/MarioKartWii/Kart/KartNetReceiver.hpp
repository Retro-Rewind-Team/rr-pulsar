#ifndef _KARTNETRECEIVER_
#define _KARTNETRECEIVER_
#include <kamek.hpp>
#include <MarioKartWii/Kart/KartLink.hpp>

namespace Kart {

// Moves an online player's kart to where their RACEDATA packets put it
class KartNetReceiver : public Link {
public:
    void RacedataHandler_calc();  // 8058998c every frame
    void RacedataHandler_unpackPackets();  // 80589f64
    void SetTarget(s32 frames);  // 8058b494 where the kart should be now, "frames" after its last packet
    void RacedataHandler_adjust();  // 8058b9f8 takes a part of the errors off

    u8 unknown_0xc[4];
    u32 timer;  // 0x10 the last packet's
    u8 unknown_0x14[4];
    s32 interval;  // 0x18 between the last two packets, in frames
    u8 unknown_0x1c[4];
    Vec3 positionError;  // 0x20 what is left to correct
    u8 unknown_0x2c[0x74 - 0x2c];
    Vec3 direction;  // 0x74 of the last packet's movement, length 1
};  // more follows

}  // namespace Kart

#endif
