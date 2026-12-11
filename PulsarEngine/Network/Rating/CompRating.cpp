#include <Network/Rating/CompRating.hpp>
#include <IO/RRComp.hpp>
#include <core/nw4r/ut/Misc.hpp>

namespace Pulsar {
namespace CompRating {

// Average of the pairwise expectations against every opponent, each clamped to 5-95%
float GetExpectedPerformance(u32 cr, const u32 *opponentRatings, u32 opponentCount) {
    if (opponentCount == 0)
        return 0.5f;
    float expected = 0.0f;
    for (u32 i = 0; i < opponentCount; ++i) {
        const float pair = 0.5f + (static_cast<float>(cr) - static_cast<float>(opponentRatings[i])) / 20000.0f;
        expected += nw4r::ut::Max(0.05f, nw4r::ut::Min(0.95f, pair));
    }
    return expected / static_cast<float>(opponentCount);
}

s32 GetRatingDelta(u32 cr, float performance, float expectedPerformance, bool reducedLoss) {
    const float difference = performance - expectedPerformance;
    float delta = difference * (difference >= 0.0f ? 350.0f : 250.0f);

    const float distance = static_cast<float>(cr - minRating) / static_cast<float>(maxRating - minRating);
    delta *= delta >= 0.0f ? 0.25f + (1.0f - distance) * 0.75f : 0.25f + distance * 0.75f;

    if (delta >= 0.0f) {
        // Gain cap tapers from 350 to 10 by 25000 CR
        float maxGain = 10.0f;
        if (cr < 25000) {
            const float remaining = 1.0f - static_cast<float>(cr - minRating) / static_cast<float>(25000 - minRating);
            maxGain = 10.0f + 340.0f * remaining * remaining;
        }
        delta = nw4r::ut::Min(maxGain, delta);
    } else {
        // Loss cap tapers from -250 at 2500 CR to -100 at 500 CR
        float maxLoss = -250.0f;
        if (cr <= 500)
            maxLoss = -100.0f;
        else if (cr < 2500)
            maxLoss = -100.0f - 150.0f * static_cast<float>(cr - 500) / 2000.0f;
        delta = nw4r::ut::Max(maxLoss, delta);
        if (reducedLoss)
            delta *= 0.5f;
    }
    return static_cast<s32>(delta >= 0.0f ? delta + 0.5f : delta - 0.5f);
}

}  // namespace CompRating
}  // namespace Pulsar
