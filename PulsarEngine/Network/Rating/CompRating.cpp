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
};

static u32 cachedPid;
static u32 cachedRatings[MODE_COUNT];

static s32 GetCurrentPid() {
    const RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    if (save.curLicenseId < 0)
        return 0;
    return save.licenses[save.curLicenseId].dwcAccUserData.gsProfileId;
}

// RRComp.pul shares the RRRating IO and mutex, the caller must hold the mutex.
// A missing file or one in another layout starts over, otherwise it could never be saved again.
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
    } else if (length != sizeof(contents)) {
        memset(&contents.pending, 0, sizeof(contents.pending));
    }
}

static bool SaveContents(const Contents &contents) {
    IO &io = *RRRating::ratingIO;
    if (!io.FolderExists(RRRating::folder) && !io.CreateFolder(RRRating::folder))
        return false;
    if (!io.CreateAndOpen(path, FILE_MODE_WRITE))
        return false;
    const s32 written = io.Write(sizeof(contents), &contents);
    io.Close();
    return written == sizeof(contents);
}

static Entry &GetEntry(File &file, u32 pid) {
    u32 slot = 0;
    for (u32 i = 0; i < capacity; ++i) {
        if (file.entries[i].pid == pid)
            return file.entries[i];
        if (file.entries[i].pid == 0 && file.entries[slot].pid != 0)
            slot = i;
    }
    Entry &entry = file.entries[slot];
    entry.pid = pid;
    for (u32 mode = 0; mode < MODE_COUNT; ++mode) entry.cr[mode] = defaultRating;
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

    Entry &entry = GetEntry(contents.file, pid);
    for (u32 i = 0; i < MODE_COUNT; ++i) {
        const u32 cr = entry.cr[i];
        cachedRatings[i] = cr < minRating ? minRating : cr > maxRating ? maxRating : cr;
    }

    const PendingPenalty &pending = contents.pending;
    if (pending.pid == static_cast<u32>(pid) && pending.mode < MODE_COUNT) {
        if (cachedRatings[pending.mode] > pending.penalizedCR)
            cachedRatings[pending.mode] = pending.penalizedCR;
        entry.cr[pending.mode] = cachedRatings[pending.mode];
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
    GetEntry(contents.file, pid).cr[mode] = cr;
    if (contents.pending.pid == static_cast<u32>(pid))
        memset(&contents.pending, 0, sizeof(contents.pending));
    SaveContents(contents);
}

void SetPendingPenalty(Mode mode, bool active) {
    const s32 pid = GetCurrentPid();
    if (pid <= 0 || RRRating::ratingIO == nullptr)
        return;
    const u32 cr = GetRating(mode);

    nw4r::ut::AutoMutexLock lock(RRRating::ratingMutex);
    alignas(0x20) Contents contents;
    LoadContents(contents);
    if (active) {
        contents.pending.pid = pid;
        contents.pending.mode = mode;
        contents.pending.penalizedCR = cr > minRating + disconnectPenalty ? cr - disconnectPenalty : minRating;
    } else if (contents.pending.pid == static_cast<u32>(pid)) {
        memset(&contents.pending, 0, sizeof(contents.pending));
    } else {
        return;
    }
    GetEntry(contents.file, pid).cr[mode] = cr;
    SaveContents(contents);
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
