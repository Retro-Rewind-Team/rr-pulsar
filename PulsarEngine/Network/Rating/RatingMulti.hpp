#ifndef _PULSAR_RATING_MULTI_
#define _PULSAR_RATING_MULTI_

#include <types.hpp>
#include <core/GS/GP/GPTypes.hpp>
#include <core/rvl/DWC/DWCLogin.hpp>

namespace Pulsar {
namespace Network {

extern float ratingMultiplier;
extern u32 raceGeneration;
extern DWC::LoginCallback originalLoginCallback;

struct MultiplierRequest {
    char buffer[0x1000];
    u32 generation;
    bool menuOnly;
};

extern float menuMultiplier;

void RefreshMenuMultiplier();
float CalculateRatingMultiplier(float multiplier, bool weekend);
float GetRatingMultiplier();
float ApplyRatingMultiplier(float change);

}  // namespace Network
}  // namespace Pulsar

#endif
