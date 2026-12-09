#ifndef _PULSAR_COMP_RATING_
#define _PULSAR_COMP_RATING_

#include <kamek.hpp>

namespace Pulsar {
namespace CompRating {

enum Mode {
    MODE_RETRO,
    MODE_CUSTOM,
    MODE_VANILLA,
    MODE_COUNT
};

const char path[] = "/RRRating/RRComp.pul";
const u32 magic = 0x52524350;  // RRCP
const u16 version = 1;
const u16 capacity = 100;
const u32 minRating = 100;
const u32 maxRating = 30000;
const u32 defaultRating = 1000;
const u32 disconnectPenalty = 100;
const u32 rejoinDisconnectPenalty = 50;

struct Entry {
    u32 pid;
    u32 cr[MODE_COUNT];
};

struct File {
    u32 magic;
    u16 version;
    u16 entryCapacity;
    Entry entries[capacity];
};

// Appended after the entries while a competitive GP is running, so a power loss still costs the disconnect penalty
struct PendingPenalty {
    u32 pid;
    u32 mode;
    u32 penalizedCR;
};

u32 GetRating(Mode mode);
void SetRating(Mode mode, u32 cr);
void SetPendingPenalty(Mode mode, u32 penalty);
void SyncRatings(const u32 *serverRatings);
float GetExpectedPerformance(u32 cr, const u32 *opponentRatings, u32 opponentCount);
s32 GetRatingDelta(u32 cr, float performance, float expectedPerformance, bool reducedLoss);

}  // namespace CompRating
}  // namespace Pulsar

#endif
