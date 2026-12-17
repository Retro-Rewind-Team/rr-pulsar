#include <IO/RRComp.hpp>
#include <Network/Rating/ServersideRating.hpp>
#include <IO/IO.hpp>
#include <IO/RRRating.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <core/nw4r/ut/Misc.hpp>

namespace Pulsar {
namespace CompRating {

u32 cachedPid;
u32 cachedRatings[MODE_COUNT];

static s32 GetCurrentPid() {
    const RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    return save.licenses[save.curLicenseId].dwcAccUserData.gsProfileId;
}

u32 Contents::Load(u32 pid, bool *found) {
    IO &io = *RRRating::ratingIO;
    s32 length = 0;
    if (io.OpenFile(path, FILE_MODE_READ)) {
        length = io.Read(sizeof(*this), this);
        io.Close();
    }
    if (length < static_cast<s32>(sizeof(File)) || file.magic != magic || file.version != version || file.entryCapacity != capacity) {
        memset(this, 0, sizeof(*this));
        file.magic = magic;
        file.version = version;
        file.entryCapacity = capacity;
    } else {
        // Older saves lack the penalty or confirmation fields.
        if (length < sizeof(File) + sizeof(PendingPenalty))
            memset(&pending, 0, sizeof(pending));
        if (length < sizeof(*this))
            memset(unconfirmed, 0, sizeof(unconfirmed));
    }

    if (found)
        *found = true;
    Entry *entries = file.entries;
    u32 slot = 0;
    for (u32 i = 0; i < capacity; ++i) {
        if (entries[i].pid == pid)
            return i;
        if (entries[i].pid == 0 && entries[slot].pid != 0)
            slot = i;
    }
    if (found)
        *found = false;
    Entry &entry = entries[slot];
    entry.pid = pid;
    for (u32 mode = 0; mode < MODE_COUNT; ++mode) entry.cr[mode] = defaultRating;
    unconfirmed[slot] = 0;
    return slot;
}

void Contents::Save() const {
    IO &io = *RRRating::ratingIO;
    if (!io.FolderExists(RRRating::folder) && !io.CreateFolder(RRRating::folder))
        return;
    if (!io.CreateAndOpen(path, FILE_MODE_WRITE))
        return;
    io.Write(sizeof(*this), this);
    io.Close();
}

u32 GetRating(Mode mode) {
    const s32 pid = GetCurrentPid();
    if (pid <= 0)
        return defaultRating;
    if (pid == cachedPid)
        return cachedRatings[mode];

    cachedPid = pid;
    for (u32 i = 0; i < MODE_COUNT; ++i) cachedRatings[i] = defaultRating;
    if (RRRating::ratingIO == nullptr)
        return defaultRating;

    nw4r::ut::AutoMutexLock lock(RRRating::ratingMutex);
    alignas(0x20) Contents contents;
    const u32 slot = contents.Load(pid);
    Entry &entry = contents.file.entries[slot];
    for (u32 i = 0; i < MODE_COUNT; ++i) {
        const u32 cr = entry.cr[i];
        cachedRatings[i] = nw4r::ut::Max(minRating, nw4r::ut::Min(cr, maxRating));
    }

    const PendingPenalty &pending = contents.pending;
    if (pending.pid == static_cast<u32>(pid) && pending.mode < MODE_COUNT) {
        if (cachedRatings[pending.mode] > pending.penalizedCR)
            cachedRatings[pending.mode] = pending.penalizedCR;
        entry.cr[pending.mode] = cachedRatings[pending.mode];
        contents.unconfirmed[slot] |= 1 << pending.mode;
        memset(&contents.pending, 0, sizeof(contents.pending));
        contents.Save();
    }
    return cachedRatings[mode];
}

void SetRating(Mode mode, u32 cr) {
    const s32 pid = GetCurrentPid();
    if (pid <= 0)
        return;
    GetRating(mode);
    cr = nw4r::ut::Max(minRating, nw4r::ut::Min(cr, maxRating));
    cachedRatings[mode] = cr;
    Network::ReportCompRating(mode, cr);
    if (RRRating::ratingIO == nullptr)
        return;

    nw4r::ut::AutoMutexLock lock(RRRating::ratingMutex);
    alignas(0x20) Contents contents;
    const u32 slot = contents.Load(pid);
    Entry &entry = contents.file.entries[slot];
    if (cr < entry.cr[mode])
        contents.unconfirmed[slot] |= 1 << mode;
    entry.cr[mode] = cr;
    if (contents.pending.pid == static_cast<u32>(pid) && contents.pending.mode == mode)
        memset(&contents.pending, 0, sizeof(contents.pending));
    contents.Save();
}

void SetPendingPenalty(Mode mode, u32 penalty) {
    const s32 pid = GetCurrentPid();
    if (pid <= 0 || RRRating::ratingIO == nullptr)
        return;
    const u32 cr = GetRating(mode);

    nw4r::ut::AutoMutexLock lock(RRRating::ratingMutex);
    alignas(0x20) Contents contents;
    const u32 slot = contents.Load(pid);
    // Keep the starting CR in memory until results replace the provisional debit.
    contents.file.entries[slot].cr[mode] = cr > minRating + penalty ? cr - penalty : minRating;
    contents.unconfirmed[slot] |= 1 << mode;
    contents.Save();
}

void SyncRatings(const u32 *serverRatings) {
    const s32 pid = GetCurrentPid();
    if (pid <= 0 || RRRating::ratingIO == nullptr)
        return;
    GetRating(MODE_RETRO);

    // The rating endpoint returns the minimum for all modes when it has no entry.
    const bool hasEntry = serverRatings[MODE_RETRO] != minRating || serverRatings[MODE_CUSTOM] != minRating || serverRatings[MODE_VANILLA] != minRating;
    u32 ratingsToReport[MODE_COUNT] = {};
    {
        nw4r::ut::AutoMutexLock lock(RRRating::ratingMutex);
        alignas(0x20) Contents contents;
        bool found;
        const u32 slot = contents.Load(pid, &found);
        Entry &entry = contents.file.entries[slot];
        u8 &unconfirmed = contents.unconfirmed[slot];
        bool changed = false;
        for (u32 mode = 0; mode < MODE_COUNT; ++mode) {
            const u32 local = cachedRatings[mode];
            const u32 server = serverRatings[mode];
            const u8 mask = 1 << mode;
            const bool needsConfirmation = (unconfirmed & mask) != 0;
            if (needsConfirmation && server == local) {
                unconfirmed &= ~mask;
                changed = true;
            } else if (!needsConfirmation && hasEntry && server >= minRating && server <= maxRating && (!found || server > local)) {
                entry.cr[mode] = server;
                cachedRatings[mode] = server;
                changed = true;
            } else if (!hasEntry || server != local) {
                ratingsToReport[mode] = local;
            }
        }
        if (changed)
            contents.Save();
    }
    for (u32 mode = 0; mode < MODE_COUNT; ++mode) {
        if (ratingsToReport[mode] != 0)
            Network::ReportCompRating(static_cast<Mode>(mode), ratingsToReport[mode]);
    }
}

}  // namespace CompRating
}  // namespace Pulsar
