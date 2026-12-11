#include <IO/RRComp.hpp>
#include <Network/Rating/ServersideRating.hpp>
#include <IO/IO.hpp>
#include <IO/RRRating.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <core/nw4r/ut/Misc.hpp>

namespace Pulsar {
namespace CompRating {

struct Contents {
    File file;
    PendingPenalty pending;
    u8 unconfirmed[capacity];  // One bit per mode for each file entry.
};

static u32 cachedPid;
static u32 cachedRatings[MODE_COUNT];

static s32 GetCurrentPid() {
    const RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    if (save.curLicenseId < 0)
        return 0;
    return save.licenses[save.curLicenseId].dwcAccUserData.gsProfileId;
}

static void LoadContents(Contents &contents) {
    IO &io = *RRRating::ratingIO;
    s32 length = 0;
    if (io.OpenFile(path, FILE_MODE_READ)) {
        length = io.Read(sizeof(contents), &contents);
        io.Close();
    }
    if (length < static_cast<s32>(sizeof(File)) || contents.file.magic != magic || contents.file.version != version || contents.file.entryCapacity != capacity) {
        memset(&contents, 0, sizeof(contents));
        contents.file.magic = magic;
        contents.file.version = version;
        contents.file.entryCapacity = capacity;
    } else {
        if (length < sizeof(File) + sizeof(PendingPenalty))
            memset(&contents.pending, 0, sizeof(contents.pending));
        if (length < sizeof(contents))
            memset(contents.unconfirmed, 0, sizeof(contents.unconfirmed));
    }
}

static void SaveContents(const Contents &contents) {
    IO &io = *RRRating::ratingIO;
    if (!io.FolderExists(RRRating::folder) && !io.CreateFolder(RRRating::folder))
        return;
    if (!io.CreateAndOpen(path, FILE_MODE_WRITE))
        return;
    io.Write(sizeof(contents), &contents);
    io.Close();
}

static Entry &GetEntry(Contents &contents, u32 pid) {
    Entry *entries = contents.file.entries;
    u32 slot = 0;
    for (u32 i = 0; i < capacity; ++i) {
        if (entries[i].pid == pid)
            return entries[i];
        if (entries[i].pid == 0 && entries[slot].pid != 0)
            slot = i;
    }
    Entry &entry = entries[slot];
    entry.pid = pid;
    for (u32 mode = 0; mode < MODE_COUNT; ++mode) entry.cr[mode] = defaultRating;
    contents.unconfirmed[slot] = 0;
    return entry;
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
    LoadContents(contents);

    Entry &entry = GetEntry(contents, pid);
    for (u32 i = 0; i < MODE_COUNT; ++i) {
        const u32 cr = entry.cr[i];
        cachedRatings[i] = cr < minRating ? minRating : cr > maxRating ? maxRating : cr;
    }

    const PendingPenalty &pending = contents.pending;
    if (pending.pid == static_cast<u32>(pid) && pending.mode < MODE_COUNT) {
        if (cachedRatings[pending.mode] > pending.penalizedCR)
            cachedRatings[pending.mode] = pending.penalizedCR;
        entry.cr[pending.mode] = cachedRatings[pending.mode];
        contents.unconfirmed[&entry - contents.file.entries] |= 1 << pending.mode;
        memset(&contents.pending, 0, sizeof(contents.pending));
        SaveContents(contents);
    }
    return cachedRatings[mode];
}

void SetRating(Mode mode, u32 cr) {
    const s32 pid = GetCurrentPid();
    if (pid <= 0)
        return;
    GetRating(mode);
    cr = cr < minRating ? minRating : cr > maxRating ? maxRating : cr;
    cachedRatings[mode] = cr;
    Network::ReportCompRating(mode, cr);
    if (RRRating::ratingIO == nullptr)
        return;

    nw4r::ut::AutoMutexLock lock(RRRating::ratingMutex);
    alignas(0x20) Contents contents;
    LoadContents(contents);
    Entry &entry = GetEntry(contents, pid);
    if (cr < entry.cr[mode])
        contents.unconfirmed[&entry - contents.file.entries] |= 1 << mode;
    entry.cr[mode] = cr;
    if (contents.pending.pid == static_cast<u32>(pid) && contents.pending.mode == mode)
        memset(&contents.pending, 0, sizeof(contents.pending));
    SaveContents(contents);
}

void SetPendingPenalty(Mode mode, u32 penalty) {
    const s32 pid = GetCurrentPid();
    if (pid <= 0 || RRRating::ratingIO == nullptr)
        return;
    const u32 cr = GetRating(mode);

    nw4r::ut::AutoMutexLock lock(RRRating::ratingMutex);
    alignas(0x20) Contents contents;
    LoadContents(contents);
    contents.pending.pid = pid;
    contents.pending.mode = mode;
    contents.pending.penalizedCR = cr > minRating + penalty ? cr - penalty : minRating;
    GetEntry(contents, pid).cr[mode] = cr;
    SaveContents(contents);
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
        LoadContents(contents);
        Entry &entry = GetEntry(contents, pid);
        u8 &unconfirmed = contents.unconfirmed[&entry - contents.file.entries];
        bool changed = false;
        for (u32 mode = 0; mode < MODE_COUNT; ++mode) {
            const u32 local = cachedRatings[mode];
            const u32 server = serverRatings[mode];
            const u8 mask = 1 << mode;
            if (unconfirmed & mask) {
                if (server == local) {
                    unconfirmed &= ~mask;
                    changed = true;
                } else {
                    ratingsToReport[mode] = local;
                }
            } else if (hasEntry && server > local && server <= maxRating) {
                entry.cr[mode] = server;
                cachedRatings[mode] = server;
                changed = true;
            } else if (!hasEntry || server != local) {
                ratingsToReport[mode] = local;
            }
        }
        if (changed)
            SaveContents(contents);
    }
    for (u32 mode = 0; mode < MODE_COUNT; ++mode) {
        if (ratingsToReport[mode] != 0)
            Network::ReportCompRating(static_cast<Mode>(mode), ratingsToReport[mode]);
    }
}

}  // namespace CompRating
}  // namespace Pulsar
