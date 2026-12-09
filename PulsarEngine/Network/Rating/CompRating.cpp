#include <Network/Rating/CompRating.hpp>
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

// Average of the pairwise expectations against every opponent, each clamped to 5-95%
float GetExpectedPerformance(u32 cr, const u32 *opponentRatings, u32 opponentCount) {
    if (opponentCount == 0)
        return 0.5f;
    float expected = 0.0f;
    for (u32 i = 0; i < opponentCount; ++i) {
        float pair = 0.5f + (static_cast<float>(cr) - static_cast<float>(opponentRatings[i])) / 20000.0f;
        pair = pair < 0.05f ? 0.05f : pair > 0.95f ? 0.95f : pair;
        expected += pair;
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
        if (delta > maxGain)
            delta = maxGain;
    } else {
        // Loss cap tapers from -250 at 2500 CR to -100 at 500 CR
        float maxLoss = -250.0f;
        if (cr <= 500)
            maxLoss = -100.0f;
        else if (cr < 2500)
            maxLoss = -100.0f - 150.0f * static_cast<float>(cr - 500) / 2000.0f;
        if (delta < maxLoss)
            delta = maxLoss;
        if (reducedLoss)
            delta *= 0.5f;
    }
    return static_cast<s32>(delta >= 0.0f ? delta + 0.5f : delta - 0.5f);
}

}  // namespace CompRating
}  // namespace Pulsar
