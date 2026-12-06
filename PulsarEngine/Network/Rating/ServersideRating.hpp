#ifndef _PULSAR_SERVERSIDE_RATING_
#define _PULSAR_SERVERSIDE_RATING_

#include <types.hpp>
#include <Network/Rating/CompRating.hpp>

namespace Pulsar {
namespace Network {

struct RatedMatch {
    u16 licenseId;
    bool useBR;
    u32 startingVR;
    u32 startingBR;
};

extern RatedMatch ratedMatch;

struct RatingResponse {
    volatile int status;
    u32 vr;
    u32 br;
    u32 cr[CompRating::MODE_COUNT];
    bool hasCR;
};

struct RatingRequest {
    char buffer[0x400];
    RatingResponse *response;
};

void ReportRating(u32 vr, u32 br);
void FinishRatedMatch();
void ReportCompRating(CompRating::Mode mode, u32 cr);
void StoreRatingUponConnection(int profileId);

}  // namespace Network
}  // namespace Pulsar

#endif
