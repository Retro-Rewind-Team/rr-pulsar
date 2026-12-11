#ifndef _PULSAR_COMP_RATING_
#define _PULSAR_COMP_RATING_

#include <types.hpp>

namespace Pulsar {
namespace CompRating {

float GetExpectedPerformance(u32 cr, const u32 *opponentRatings, u32 opponentCount);
s32 GetRatingDelta(u32 cr, float performance, float expectedPerformance, bool reducedLoss);

}  // namespace CompRating
}  // namespace Pulsar

#endif
