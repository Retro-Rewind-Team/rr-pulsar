#ifndef _PULSAR_RR_COMP_
#define _PULSAR_RR_COMP_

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

// Legacy saves stored one pending penalty for all profiles.
struct PendingPenalty {
    u32 pid;
    u32 mode;
    u32 penalizedCR;
};

struct Contents {
    File file;
    PendingPenalty pending;
    u8 unconfirmed[capacity];  // One bit per mode for each file entry.

    u32 Load(u32 pid, bool *found = nullptr);
    void Save() const;
};

extern u32 cachedPid;
extern u32 cachedRatings[MODE_COUNT];

u32 GetRating(Mode mode);
void SetRating(Mode mode, u32 cr);
void SetPendingPenalty(Mode mode, u32 penalty);
void SyncRatings(const u32 *serverRatings);

}  // namespace CompRating
}  // namespace Pulsar

#endif
