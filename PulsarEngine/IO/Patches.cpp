/*
 * Loose Archive Overrides
 *
 * Developed by patchzy as part of the Retro Rewind project.
 *
 * Copyright (C) Retro Rewind.
 * SPDX-License-Identifier: MIT
 *
 * This code is licensed under the MIT License.
 *
 * Credit is not legally required, but if you use or adapt this system,
 * please consider crediting patchzy and/or Retro Rewind team.
 */

#include <kamek.hpp>
#include <PulsarSystem.hpp>
#include <RetroRewindChannel.hpp>
#include <IO/FSTIndex.hpp>
#include <IO/Patches.hpp>
#include <IO/SDIO.hpp>
#include <Settings/Settings.hpp>
#include <include/c_stdio.h>
#include <include/c_stdlib.h>
#include <include/c_string.h>
#include <MarioKartWii/Archive/ArchiveFile.hpp>
#include <core/egg/Archive.hpp>
#include <core/egg/Decomp.hpp>
#include <core/RK/RKSystem.hpp>
#include <core/egg/DVD/DvdRipper.hpp>
#include <core/egg/mem/Heap.hpp>
#include <core/nw4r/ut/Misc.hpp>
#include <core/rvl/arc/arc.hpp>
#include <core/rvl/dvd/dvd.hpp>
#include <core/rvl/OS/OSBootInfo.hpp>
#include <core/rvl/OS/OS.hpp>
#include <core/rvl/OS/OSCache.hpp>

namespace Pulsar {
namespace IOOverrides {

// `/patches` supports whole-file redirects, tagged archive-member overrides, and modding archives.
// Tagged files use `member.ext.ArchiveTag`; bundled files use `ModName.ArchiveTag.szs` U8 archives.
const char kModsRoot[] = "/patches";
const char kModsRootPrefix[] = "/patches/";
const u32 kMaxOverridesTotal = 4096;
const u32 kBRSAROverrideSlotCount = 1024;
const u32 kOverrideMaxGrowthOnSourceHeap = 0x100000;
const u32 kInvalidPoolOffset = 0xFFFFFFFFu;
const s32 kInvalidDVDEntryNum = -1;
const u16 kInvalidScratchIndex16 = 0xFFFFu;
const u32 kU8Magic = 0x55aa382d;
const u32 kYaz0Magic = 0x59617a30;
const u32 kDefaultOverridePriority = 1000;

enum OverrideEntryFlags {
    OVERRIDEENTRYFLAG_NONE = 0,
    OVERRIDEENTRYFLAG_HAS_SUBPATH = (1 << 0),
    OVERRIDEENTRYFLAG_IS_DELETE = (1 << 1),
    OVERRIDEENTRYFLAG_SOURCE_YAZ0 = (1 << 2)
};

struct TaggedOverrideEntry {
    u32 sourcePathOffset;
    s32 sourceEntryNum;
    u32 matchPathOffset;
    u32 dataOffset;
    u32 size;
    u16 tagId;
    u16 flags;
};

struct WholeFileOverrideEntry {
    u32 sourcePathOffset;
    s32 sourceEntryNum;
    u32 basenameHash;
};

enum BRSAROverrideType {
    BRSAROVERRIDE_INVALID = 0,
    BRSAROVERRIDE_BRWSD,
    BRSAROVERRIDE_BRBNK,
    BRSAROVERRIDE_BRSEQ
};

struct BRSAROverrideSlot {
    u32 sourcePathOffset;
    s32 sourceEntryNum;
    u32 dataOffset;
    u32 size;
    u32 fileDataSize;
    u32 waveDataOffset;
    u32 waveDataSize;
    u8 type;
    u8 layoutState;
    u16 flags;
};

struct OverrideTagEntry {
    u32 nameOffset;
    u16 startIndex;
    u16 count;
};

// Built on first use and kept persistent because archive loads are a hot path.
struct OverrideDatabase {
    void *block;
    u32 blockSize;
    EGG::Heap *heap;

    char *stringPool;
    u32 stringPoolSize;
    u32 stringPoolUsed;

    OverrideTagEntry *tags;
    u32 tagCount;
    u32 tagCapacity;

    TaggedOverrideEntry *taggedEntries;
    u32 taggedCount;

    WholeFileOverrideEntry *wholeFileEntries;
    u32 wholeFileCount;

    BRSAROverrideSlot *brsarSlots;
    u32 brsarSlotCount;
    u32 brsarCount;
};

struct LooseOverrideScratch {
    u16 *nodeOverrideIndex;
    u32 nodeOverrideCapacity;
    u32 *entryAppliedBits;
    u32 entryAppliedCapacity;
    u16 *basenameHashHeads16;
    u16 *basenameHashNext16;
    s32 *basenameHashHeads32;
    s32 *basenameHashNext32;
    u32 basenameHashCapacity;
    bool useWideBasenameIndices;
    u32 *repackOffsets;
    u32 *repackSizes;
    u32 *repackOriginalSizes;
    u32 *repackOrder;
    u32 repackCapacity;
    EGG::Heap *heap;
};

struct ScanBuildState {
    OverrideDatabase *database;
    TaggedOverrideEntry *taggedEntries;
    u32 taggedCount;
    bool taggedTruncated;
    WholeFileOverrideEntry *wholeFileEntries;
    u32 wholeFileCount;
    bool wholeFileTruncated;
    BRSAROverrideSlot *brsarSlots;
    u32 brsarCount;
    bool brsarTruncated;
    u32 stringBytes;
    u32 tagStringBytes;
    u8 *brsarSlotOccupied;
};

struct U8Node {
    u32 typeName;
    u32 dataOffset;
    u32 dataSize;
};

struct FSTEntry {
    u32 typeName;
    u32 offset;
    u32 size;
};

struct PendingStructuralAddCandidate {
    u16 parentDirIndex;
    u16 overrideIndex;
};

struct PendingStructuralAdd {
    u16 parentDirIndex;
    u16 overrideIndex;
    u32 pathOffset;
    u32 nameOffset;
};

struct StructuralChildRef {
    u32 oldNodeIndex;
    u32 addedFileIndex;
    const char *name;
    bool isAddedFile;
};

static OverrideDatabase sOverrideDatabase = {};
static OverrideDatabase *sActiveOverrideDatabase = &sOverrideDatabase;
static bool sOverrideIndicesAttempted = false;
static bool sModsRootChecked = false;
static bool sModsRootPresent = false;
static char sModsRootPath[OVERRIDE_MAX_PATH] = "/patches";
static bool sOverrideCacheStateInitialized = false;
static bool sCachedLooseOverridesEnabled = false;
static char sCachedModFolder[OVERRIDE_MAX_PATH] = "";
static char sLastUIArchiveBase[32] = "";
static LooseOverrideScratch sLooseOverrideScratch = {};

static bool EndsWithIgnoreCase(const char *str, const char *suffix) {
    if (str == nullptr || suffix == nullptr)
        return false;
    const size_t strLen = strlen(str);
    const size_t suffixLen = strlen(suffix);
    if (suffixLen > strLen)
        return false;
    const char *tail = str + (strLen - suffixLen);
    for (size_t i = 0; i < suffixLen; ++i) {
        char a = tail[i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z')
            a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z')
            b = static_cast<char>(b - 'A' + 'a');
        if (a != b)
            return false;
    }
    return true;
}

static const char *FindLastChar(const char *str, char needle) {
    if (str == nullptr)
        return nullptr;
    const char *last = nullptr;
    const char *cursor = str;
    while ((cursor = strchr(cursor, needle)) != nullptr) {
        last = cursor;
        ++cursor;
    }
    return last;
}

static const char *FindBasename(const char *path) {
    if (path == nullptr)
        return nullptr;
    const char *lastSlash = FindLastChar(path, '/');
    return lastSlash ? lastSlash + 1 : path;
}

static u32 GetOverridePriorityFromPath(const char *path) {
    const char *basename = FindBasename(path);
    if (basename == nullptr || basename[0] == '\0')
        return kDefaultOverridePriority;

    u32 value = 0;
    u32 index = 0;
    while (basename[index] >= '0' && basename[index] <= '9') {
        value = value * 10 + static_cast<u32>(basename[index] - '0');
        if (value > kDefaultOverridePriority)
            value = kDefaultOverridePriority;
        ++index;
    }

    if (index == 0 || basename[index] != '.')
        return kDefaultOverridePriority;
    return value;
}

static s32 CompareSourcePathPriorityForLastWins(const char *lhsPath, const char *rhsPath) {
    const u32 lhsPriority = GetOverridePriorityFromPath(lhsPath);
    const u32 rhsPriority = GetOverridePriorityFromPath(rhsPath);

    if (lhsPriority > rhsPriority)
        return -1;
    if (lhsPriority < rhsPriority)
        return 1;

    if (lhsPath == nullptr || rhsPath == nullptr)
        return 0;
    return strcmp(lhsPath, rhsPath);
}

static s32 CompareSourcePathPriorityForFirstWins(const char *lhsPath, const char *rhsPath) {
    const u32 lhsPriority = GetOverridePriorityFromPath(lhsPath);
    const u32 rhsPriority = GetOverridePriorityFromPath(rhsPath);

    if (lhsPriority < rhsPriority)
        return -1;
    if (lhsPriority > rhsPriority)
        return 1;

    if (lhsPath == nullptr || rhsPath == nullptr)
        return 0;
    return strcmp(lhsPath, rhsPath);
}

struct HeapCandidate {
    EGG::Heap *heap;
    u32 reclaimedBytes;
};

static EGG::Heap *FindHeapWithSpace(const HeapCandidate *candidates, u32 count, u32 requiredSize) {
    if (candidates == nullptr)
        return nullptr;

    for (u32 i = 0; i < count; ++i) {
        EGG::Heap *heap = candidates[i].heap;
        if (heap == nullptr)
            continue;

        bool alreadyChecked = false;
        for (u32 j = 0; j < i; ++j) {
            if (candidates[j].heap == heap && candidates[j].reclaimedBytes >= candidates[i].reclaimedBytes) {
                alreadyChecked = true;
                break;
            }
        }
        if (alreadyChecked)
            continue;

        if (heap->getAllocatableSize(0x20) + candidates[i].reclaimedBytes >= requiredSize) {
            return heap;
        }
    }
    return nullptr;
}

static void ToLowerCopy(char *dest, const char *src, u32 destSize) {
    u32 i = 0;
    for (; src[i] != '\0' && i + 1 < destSize; ++i) {
        char c = src[i];
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
        dest[i] = c;
    }
    dest[i] = '\0';
}

static void ToLowerInPlace(char *str) {
    for (; *str != '\0'; ++str) {
        if (*str >= 'A' && *str <= 'Z')
            *str = static_cast<char>(*str - 'A' + 'a');
    }
}

static u32 ReadBE32(const void *data) {
    const u8 *bytes = reinterpret_cast<const u8 *>(data);
    return (static_cast<u32>(bytes[0]) << 24) | (static_cast<u32>(bytes[1]) << 16) | (static_cast<u32>(bytes[2]) << 8) | static_cast<u32>(bytes[3]);
}

static u32 HashString(const char *name, bool lowerCase) {
    if (name == nullptr)
        return 0;
    u32 hash = 2166136261u;
    for (const char *cursor = name; *cursor != '\0'; ++cursor) {
        char c = *cursor;
        if (lowerCase && c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
        hash ^= static_cast<u8>(c);
        hash *= 16777619u;
    }
    return hash;
}

static const char *GetPooledString(const OverrideDatabase &database, u32 offset) {
    if (database.stringPool == nullptr || offset >= database.stringPoolUsed)
        return nullptr;
    return database.stringPool + offset;
}

static bool TryParseArchiveTag(const char *relativePath, char *strippedName, u32 strippedNameSize, char *archiveTagLower, u32 archiveTagLowerSize) {
    if (strippedName != nullptr && strippedNameSize > 0)
        strippedName[0] = '\0';
    if (archiveTagLower != nullptr && archiveTagLowerSize > 0)
        archiveTagLower[0] = '\0';
    if (relativePath == nullptr || strippedName == nullptr || strippedNameSize == 0 || archiveTagLower == nullptr || archiveTagLowerSize == 0) {
        return false;
    }

    const char *filename = FindLastChar(relativePath, '/');
    if (filename != nullptr) {
        ++filename;
    } else {
        filename = relativePath;
    }

    const char *lastDot = FindLastChar(filename, '.');
    if (lastDot == nullptr || lastDot == filename || lastDot[1] == '\0') {
        return false;
    }

    const char *extDot = nullptr;
    for (const char *p = filename; p < lastDot; ++p) {
        if (*p == '.')
            extDot = p;
    }

    // Require `name.ext.Tag` so plain files like `Common.szs` stay whole-file redirects.
    if (extDot == nullptr || extDot == filename || extDot + 1 >= lastDot) {
        return false;
    }

    const u32 prefixLen = static_cast<u32>(lastDot - relativePath);
    // Refuse to index an entry if its decoded member path would have to be truncated.
    if (prefixLen + 1 > strippedNameSize) {
        return false;
    }

    memcpy(strippedName, relativePath, prefixLen);
    strippedName[prefixLen] = '\0';
    ToLowerCopy(archiveTagLower, lastDot + 1, archiveTagLowerSize);
    return true;
}

static bool StripDeleteSuffixInPlace(char *path) {
    if (path == nullptr)
        return false;
    const size_t len = strlen(path);
    static const char kDeleteSuffix[] = ".delete";
    const size_t suffixLen = sizeof(kDeleteSuffix) - 1;
    if (len < suffixLen)
        return false;

    char *tail = path + (len - suffixLen);
    if (!EndsWithIgnoreCase(path, kDeleteSuffix))
        return false;

    tail[0] = '\0';
    return true;
}

static bool DecodeOverrideRelativePath(char *dest, u32 destSize, const char *src) {
    if (dest == nullptr || destSize == 0)
        return false;
    if (src == nullptr) {
        dest[0] = '\0';
        return true;
    }

    u32 writeIdx = 0;
    const char *cursor = src;

    // `[button][timg]icon.tpl.Channel` matches `button/timg/icon.tpl.Channel`.
    while (*cursor == '[') {
        const char *close = strchr(cursor + 1, ']');
        if (close == nullptr || close == cursor + 1) {
            break;
        }

        const u32 segmentLen = static_cast<u32>(close - (cursor + 1));
        if (writeIdx + segmentLen + 1 >= destSize) {
            dest[0] = '\0';
            return false;
        }

        memcpy(dest + writeIdx, cursor + 1, segmentLen);
        writeIdx += segmentLen;
        dest[writeIdx++] = '/';
        cursor = close + 1;
    }

    for (; *cursor != '\0'; ++cursor) {
        if (writeIdx + 1 >= destSize) {
            dest[0] = '\0';
            return false;
        }
        dest[writeIdx++] = *cursor;
    }

    dest[writeIdx] = '\0';
    return true;
}

static bool ExtractTaggedOverrideMetadata(const char *relativePath, char *strippedName, u32 strippedNameSize, char *archiveTagLower, u32 archiveTagLowerSize, bool &outIsDelete) {
    outIsDelete = false;
    if (!TryParseArchiveTag(relativePath, strippedName, strippedNameSize, archiveTagLower, archiveTagLowerSize)) {
        return false;
    }

    outIsDelete = StripDeleteSuffixInPlace(strippedName);
    return strippedName[0] != '\0';
}

static bool GetTaggedEntryMatchName(const TaggedOverrideEntry &entry, char *outName, u32 outNameSize) {
    if (outName == nullptr || outNameSize == 0)
        return false;

    char decodedPath[OVERRIDE_MAX_PATH];
    char archiveTagLower[OVERRIDE_MAX_NAME];
    bool isDelete = false;
    const char *relativePath = (sActiveOverrideDatabase != nullptr ? GetPooledString(*sActiveOverrideDatabase, entry.matchPathOffset) : static_cast<const char *>(nullptr));
    if (relativePath == nullptr || !DecodeOverrideRelativePath(decodedPath, sizeof(decodedPath), relativePath)) {
        outName[0] = '\0';
        return false;
    }
    return ExtractTaggedOverrideMetadata(decodedPath, outName, outNameSize, archiveTagLower, sizeof(archiveTagLower), isDelete);
}

static bool GetWholeFileEntryBasenameLower(const WholeFileOverrideEntry &entry, char *outBasename, u32 outSize) {
    if (outBasename == nullptr || outSize == 0)
        return false;

    const char *relativePath = (sActiveOverrideDatabase != nullptr ? GetPooledString(*sActiveOverrideDatabase, entry.sourcePathOffset) : static_cast<const char *>(nullptr));
    if (relativePath == nullptr) {
        outBasename[0] = '\0';
        return false;
    }

    const char *basename = FindBasename(relativePath);
    if (basename == nullptr) {
        outBasename[0] = '\0';
        return false;
    }
    ToLowerCopy(outBasename, basename, outSize);
    return outBasename[0] != '\0';
}

static bool GetTagIdForName(OverrideDatabase &database, const char *tagName, u16 &outTagId) {
    outTagId = 0;
    if (tagName == nullptr || tagName[0] == '\0' || database.tags == nullptr)
        return false;

    for (u32 i = 0; i < database.tagCount; ++i) {
        const char *existing = GetPooledString(database, database.tags[i].nameOffset);
        if (existing != nullptr && strcmp(existing, tagName) == 0) {
            outTagId = static_cast<u16>(i);
            return true;
        }
    }

    if (database.tagCount >= database.tagCapacity)
        return false;

    const u32 tagLen = static_cast<u32>(strlen(tagName)) + 1;
    if (database.stringPool == nullptr || database.stringPoolUsed + tagLen > database.stringPoolSize)
        return false;

    const u32 offset = database.stringPoolUsed;
    memcpy(database.stringPool + offset, tagName, tagLen);
    database.stringPoolUsed += tagLen;

    outTagId = static_cast<u16>(database.tagCount);
    database.tags[database.tagCount].nameOffset = offset;
    database.tags[database.tagCount].startIndex = 0;
    database.tags[database.tagCount].count = 0;
    ++database.tagCount;
    return true;
}

static bool AddRelativePathToPool(OverrideDatabase &database, const char *relativePath, u32 &outOffset) {
    outOffset = 0;
    if (relativePath == nullptr || database.stringPool == nullptr)
        return false;

    const u32 pathLen = static_cast<u32>(strlen(relativePath)) + 1;
    if (database.stringPoolUsed + pathLen > database.stringPoolSize)
        return false;

    outOffset = database.stringPoolUsed;
    memcpy(database.stringPool + outOffset, relativePath, pathLen);
    database.stringPoolUsed += pathLen;
    return true;
}

static bool IsSupportedBRSAROverrideTypeSuffix(const char *suffix, u8 &outType) {
    outType = BRSAROVERRIDE_INVALID;
    if (suffix == nullptr)
        return false;

    if (strcmp(suffix, ".brwsd") == 0 || strcmp(suffix, ".rwsd") == 0) {
        outType = BRSAROVERRIDE_BRWSD;
        return true;
    }
    if (strcmp(suffix, ".brbnk") == 0 || strcmp(suffix, ".rbnk") == 0) {
        outType = BRSAROVERRIDE_BRBNK;
        return true;
    }
    if (strcmp(suffix, ".brseq") == 0 || strcmp(suffix, ".rseq") == 0) {
        outType = BRSAROVERRIDE_BRSEQ;
        return true;
    }
    return false;
}

static bool TryParseExactFileId(const char *stem, u32 &outFileId) {
    outFileId = 0;
    if (stem == nullptr || stem[0] == '\0')
        return false;

    u32 value = 0;
    u32 index = 0;
    while (stem[index] >= '0' && stem[index] <= '9') {
        value = value * 10 + static_cast<u32>(stem[index] - '0');
        ++index;
    }
    if (index == 0)
        return false;
    if (stem[index] != '\0')
        return false;

    outFileId = value;
    return true;
}

static bool TryParseBRSAROverride(const char *relativePath, u32 &outFileId, u8 &outType) {
    outFileId = 0;
    outType = BRSAROVERRIDE_INVALID;
    if (relativePath == nullptr)
        return false;

    const char *filename = FindBasename(relativePath);
    if (filename == nullptr || filename[0] == '\0')
        return false;

    char lowerName[OVERRIDE_MAX_PATH];
    ToLowerCopy(lowerName, filename, sizeof(lowerName));

    const char *lastDot = FindLastChar(lowerName, '.');
    if (lastDot == nullptr)
        return false;

    u8 type = BRSAROVERRIDE_INVALID;
    if (!IsSupportedBRSAROverrideTypeSuffix(lastDot, type))
        return false;

    const char *firstDot = strchr(lowerName, '.');
    if (firstDot == nullptr || firstDot == lowerName)
        return false;
    if (firstDot != lastDot && firstDot + 1 >= lastDot) {
        // Reject malformed names such as `<fileId>..brwsd`.
        return false;
    }

    const u32 idLen = static_cast<u32>(firstDot - lowerName);
    if (idLen == 0 || idLen >= sizeof(lowerName))
        return false;

    char fileIdStem[OVERRIDE_MAX_PATH];
    memcpy(fileIdStem, lowerName, idLen);
    fileIdStem[idLen] = '\0';

    if (firstDot != lastDot) {
        const char *secondDot = strchr(firstDot + 1, '.');
        if (secondDot != nullptr && secondDot < lastDot && firstDot[1] >= '0' && firstDot[1] <= '9') {
            // Per-sound names are not whole-file BRSAR overrides.
            return false;
        }
        for (const char *c = firstDot + 1; c < lastDot; ++c) {
            if (*c == '-') {
                // Per-character names are not whole-file BRSAR overrides.
                return false;
            }
        }
    }

    // `<fileId>.<type>` or `<fileId>.<anything>.<type>`
    if (!TryParseExactFileId(fileIdStem, outFileId))
        return false;

    outType = type;
    return true;
}

static int CompareTaggedOverrideEntries(const void *left, const void *right) {
    const TaggedOverrideEntry &lhs = *static_cast<const TaggedOverrideEntry *>(left);
    const TaggedOverrideEntry &rhs = *static_cast<const TaggedOverrideEntry *>(right);
    if (lhs.tagId < rhs.tagId)
        return -1;
    if (lhs.tagId > rhs.tagId)
        return 1;

    char lhsName[OVERRIDE_MAX_PATH];
    char rhsName[OVERRIDE_MAX_PATH];
    const bool lhsParsed = GetTaggedEntryMatchName(lhs, lhsName, sizeof(lhsName));
    const bool rhsParsed = GetTaggedEntryMatchName(rhs, rhsName, sizeof(rhsName));
    if (!lhsParsed && !rhsParsed)
        return 0;
    if (!lhsParsed)
        return -1;
    if (!rhsParsed)
        return 1;

    const s32 nameCompare = strcmp(lhsName, rhsName);
    if (nameCompare != 0)
        return nameCompare;

    return CompareSourcePathPriorityForLastWins((sActiveOverrideDatabase != nullptr ? GetPooledString(*sActiveOverrideDatabase, lhs.sourcePathOffset) : static_cast<const char *>(nullptr)),
      (sActiveOverrideDatabase != nullptr ? GetPooledString(*sActiveOverrideDatabase, rhs.sourcePathOffset) : static_cast<const char *>(nullptr)));
}

static void BuildTaggedOverrideRanges(OverrideDatabase &database) {
    if (database.tags == nullptr || database.tagCount == 0)
        return;

    for (u32 i = 0; i < database.tagCount; ++i) {
        database.tags[i].startIndex = 0;
        database.tags[i].count = 0;
    }

    if (database.taggedEntries == nullptr || database.taggedCount == 0)
        return;

    for (u32 i = 0; i < database.taggedCount; ++i) {
        const u16 tagId = database.taggedEntries[i].tagId;
        if (tagId >= database.tagCount)
            continue;

        OverrideTagEntry &tag = database.tags[tagId];
        if (tag.count == 0) {
            tag.startIndex = static_cast<u16>(i);
        }
        ++tag.count;
    }
}

static bool FindArchiveTagId(const OverrideDatabase &database, const char *archiveBaseLower, u16 &outTagId) {
    outTagId = 0;
    if (database.tags == nullptr || database.tagCount == 0 || archiveBaseLower == nullptr || archiveBaseLower[0] == '\0') {
        return false;
    }

    for (u32 i = 0; i < database.tagCount; ++i) {
        const char *tagName = GetPooledString(database, database.tags[i].nameOffset);
        if (tagName != nullptr && strcmp(tagName, archiveBaseLower) == 0) {
            outTagId = static_cast<u16>(i);
            return true;
        }
    }
    return false;
}

static bool FindArchiveTagRangeById(const OverrideDatabase &database, u16 tagId, u32 &start, u32 &end) {
    start = 0;
    end = 0;
    if (database.tags == nullptr || database.taggedEntries == nullptr || database.taggedCount == 0 || tagId >= database.tagCount) {
        return false;
    }

    const OverrideTagEntry &tag = database.tags[tagId];
    if (tag.count == 0)
        return false;

    start = tag.startIndex;
    end = start + tag.count;
    return end > start;
}

static u32 GetBasenameHashCapacity(u32 nodeCapacity) {
    u32 capacity = 8;
    u32 target = (nodeCapacity > 0x7FFFFFFFu) ? 0xFFFFFFFFu : (nodeCapacity * 2);
    if (target < 8)
        target = 8;
    while (capacity < target && capacity < 0x80000000u) {
        capacity <<= 1;
    }
    return capacity;
}

static void FreeOverrideDatabase(OverrideDatabase &database) {
    if (database.block != nullptr && database.heap != nullptr) {
        EGG::Heap::free(database.block, database.heap);
    }
    database = OverrideDatabase();
}

static u32 CountAppliedEntries(const u32 *entryAppliedBits, u32 entryCapacity) {
    u32 appliedCount = 0;
    for (u32 i = 0; i < entryCapacity; ++i) {
        if ((entryAppliedBits != nullptr && (entryAppliedBits[i >> 5] & (1u << (i & 31))) != 0))
            ++appliedCount;
    }
    return appliedCount;
}

static u32 GetLooseOverrideScratchFootprint(u32 nodeCapacity, u32 entryCapacity, u32 repackCapacity, u32 basenameHashCapacity, bool useWideBasenameIndices) {
    u32 footprint = 0;
    footprint += nw4r::ut::RoundUp(sizeof(u16) * nodeCapacity, 0x20);
    footprint += nw4r::ut::RoundUp(sizeof(u32) * ((entryCapacity + 31) >> 5), 0x20);
    if (useWideBasenameIndices) {
        footprint += nw4r::ut::RoundUp(sizeof(s32) * nodeCapacity, 0x20);
        footprint += nw4r::ut::RoundUp(sizeof(s32) * basenameHashCapacity, 0x20);
    } else {
        footprint += nw4r::ut::RoundUp(sizeof(u16) * nodeCapacity, 0x20);
        footprint += nw4r::ut::RoundUp(sizeof(u16) * basenameHashCapacity, 0x20);
    }
    if (repackCapacity > 0) {
        footprint += nw4r::ut::RoundUp(sizeof(u32) * repackCapacity, 0x20) * 4;
    }
    return footprint;
}

static void FreeLooseOverrideScratch(LooseOverrideScratch &scratch) {
    if (scratch.heap != nullptr) {
        if (scratch.nodeOverrideIndex != nullptr)
            EGG::Heap::free(scratch.nodeOverrideIndex, scratch.heap);
        if (scratch.entryAppliedBits != nullptr)
            EGG::Heap::free(scratch.entryAppliedBits, scratch.heap);
        if (scratch.basenameHashHeads16 != nullptr)
            EGG::Heap::free(scratch.basenameHashHeads16, scratch.heap);
        if (scratch.basenameHashNext16 != nullptr)
            EGG::Heap::free(scratch.basenameHashNext16, scratch.heap);
        if (scratch.basenameHashHeads32 != nullptr)
            EGG::Heap::free(scratch.basenameHashHeads32, scratch.heap);
        if (scratch.basenameHashNext32 != nullptr)
            EGG::Heap::free(scratch.basenameHashNext32, scratch.heap);
        if (scratch.repackOffsets != nullptr)
            EGG::Heap::free(scratch.repackOffsets, scratch.heap);
        if (scratch.repackSizes != nullptr)
            EGG::Heap::free(scratch.repackSizes, scratch.heap);
        if (scratch.repackOriginalSizes != nullptr)
            EGG::Heap::free(scratch.repackOriginalSizes, scratch.heap);
        if (scratch.repackOrder != nullptr)
            EGG::Heap::free(scratch.repackOrder, scratch.heap);
    }
    scratch = LooseOverrideScratch();
}

static EGG::Heap *GetLooseOverrideScratchHeap(u32 requiredSize, EGG::Heap *fallbackHeap) {
    const u32 currentFootprint = GetLooseOverrideScratchFootprint(sLooseOverrideScratch.nodeOverrideCapacity, sLooseOverrideScratch.entryAppliedCapacity, sLooseOverrideScratch.repackCapacity,
      sLooseOverrideScratch.basenameHashCapacity, sLooseOverrideScratch.useWideBasenameIndices);
    HeapCandidate candidates[5];
    candidates[0].heap = RKSystem::mInstance.EGGRootMEM2;
    candidates[0].reclaimedBytes = 0;
    candidates[1].heap = sLooseOverrideScratch.heap;
    // Scratch contents are transient per archive load, so growth can reclaim the old buffers first.
    candidates[1].reclaimedBytes = currentFootprint;
    candidates[2].heap = (System::sInstance != nullptr ? static_cast<EGG::Heap *>(System::sInstance->heap) : static_cast<EGG::Heap *>(nullptr));
    candidates[2].reclaimedBytes = 0;
    candidates[3].heap = RKSystem::mInstance.EGGRootMEM1;
    candidates[3].reclaimedBytes = 0;
    candidates[4].heap = fallbackHeap;
    candidates[4].reclaimedBytes = 0;
    return FindHeapWithSpace(candidates, 5, requiredSize);
}

static bool EnsureLooseOverrideScratchCapacity(u32 nodeCapacity, u32 entryCapacity, u32 repackCapacity, EGG::Heap *fallbackHeap) {
    if (nodeCapacity == 0 || entryCapacity == 0)
        return false;
    const u32 basenameHashCapacity = GetBasenameHashCapacity(nodeCapacity);
    const bool useWideBasenameIndices = sLooseOverrideScratch.useWideBasenameIndices || (nodeCapacity > 65534);
    if (sLooseOverrideScratch.nodeOverrideCapacity >= nodeCapacity && sLooseOverrideScratch.entryAppliedCapacity >= entryCapacity && sLooseOverrideScratch.basenameHashCapacity >= basenameHashCapacity
      && sLooseOverrideScratch.repackCapacity >= repackCapacity && sLooseOverrideScratch.useWideBasenameIndices == useWideBasenameIndices && sLooseOverrideScratch.nodeOverrideIndex != nullptr
      && sLooseOverrideScratch.entryAppliedBits != nullptr
      && ((useWideBasenameIndices && sLooseOverrideScratch.basenameHashHeads32 != nullptr && sLooseOverrideScratch.basenameHashNext32 != nullptr)
        || (!useWideBasenameIndices && sLooseOverrideScratch.basenameHashHeads16 != nullptr && sLooseOverrideScratch.basenameHashNext16 != nullptr))
      && (repackCapacity == 0
        || (sLooseOverrideScratch.repackOffsets != nullptr && sLooseOverrideScratch.repackSizes != nullptr && sLooseOverrideScratch.repackOriginalSizes != nullptr
          && sLooseOverrideScratch.repackOrder != nullptr))) {
        return true;
    }

    const u32 targetNodeCapacity = nw4r::ut::Max(sLooseOverrideScratch.nodeOverrideCapacity, nodeCapacity);
    const u32 targetEntryCapacity = nw4r::ut::Max(sLooseOverrideScratch.entryAppliedCapacity, entryCapacity);
    const u32 targetBasenameHashCapacity = nw4r::ut::Max(sLooseOverrideScratch.basenameHashCapacity, basenameHashCapacity);
    const u32 targetRepackCapacity = nw4r::ut::Max(sLooseOverrideScratch.repackCapacity, repackCapacity);
    const u32 requiredSize = GetLooseOverrideScratchFootprint(targetNodeCapacity, targetEntryCapacity, targetRepackCapacity, targetBasenameHashCapacity, useWideBasenameIndices);

    EGG::Heap *heap = GetLooseOverrideScratchHeap(requiredSize, fallbackHeap);
    if (heap == nullptr) {
        return false;
    }

    FreeLooseOverrideScratch(sLooseOverrideScratch);

    sLooseOverrideScratch.nodeOverrideIndex = EGG::Heap::alloc<u16>(sizeof(u16) * targetNodeCapacity, 0x20, heap);
    sLooseOverrideScratch.entryAppliedBits = EGG::Heap::alloc<u32>(sizeof(u32) * ((targetEntryCapacity + 31) >> 5), 0x20, heap);
    if (useWideBasenameIndices) {
        sLooseOverrideScratch.basenameHashHeads32 = EGG::Heap::alloc<s32>(sizeof(s32) * targetBasenameHashCapacity, 0x20, heap);
        sLooseOverrideScratch.basenameHashNext32 = EGG::Heap::alloc<s32>(sizeof(s32) * targetNodeCapacity, 0x20, heap);
    } else {
        sLooseOverrideScratch.basenameHashHeads16 = EGG::Heap::alloc<u16>(sizeof(u16) * targetBasenameHashCapacity, 0x20, heap);
        sLooseOverrideScratch.basenameHashNext16 = EGG::Heap::alloc<u16>(sizeof(u16) * targetNodeCapacity, 0x20, heap);
    }
    if (targetRepackCapacity > 0) {
        sLooseOverrideScratch.repackOffsets = EGG::Heap::alloc<u32>(sizeof(u32) * targetRepackCapacity, 0x20, heap);
        sLooseOverrideScratch.repackSizes = EGG::Heap::alloc<u32>(sizeof(u32) * targetRepackCapacity, 0x20, heap);
        sLooseOverrideScratch.repackOriginalSizes = EGG::Heap::alloc<u32>(sizeof(u32) * targetRepackCapacity, 0x20, heap);
        sLooseOverrideScratch.repackOrder = EGG::Heap::alloc<u32>(sizeof(u32) * targetRepackCapacity, 0x20, heap);
    }

    if (sLooseOverrideScratch.nodeOverrideIndex == nullptr || sLooseOverrideScratch.entryAppliedBits == nullptr
      || (useWideBasenameIndices && (sLooseOverrideScratch.basenameHashHeads32 == nullptr || sLooseOverrideScratch.basenameHashNext32 == nullptr))
      || (!useWideBasenameIndices && (sLooseOverrideScratch.basenameHashHeads16 == nullptr || sLooseOverrideScratch.basenameHashNext16 == nullptr))
      || (targetRepackCapacity > 0
        && (sLooseOverrideScratch.repackOffsets == nullptr || sLooseOverrideScratch.repackSizes == nullptr || sLooseOverrideScratch.repackOriginalSizes == nullptr
          || sLooseOverrideScratch.repackOrder == nullptr))) {
        FreeLooseOverrideScratch(sLooseOverrideScratch);
        return false;
    }

    sLooseOverrideScratch.nodeOverrideCapacity = targetNodeCapacity;
    sLooseOverrideScratch.entryAppliedCapacity = targetEntryCapacity;
    sLooseOverrideScratch.basenameHashCapacity = targetBasenameHashCapacity;
    sLooseOverrideScratch.useWideBasenameIndices = useWideBasenameIndices;
    sLooseOverrideScratch.repackCapacity = targetRepackCapacity;
    sLooseOverrideScratch.heap = heap;
    return true;
}

static void BuildArchiveBasenameLookup16(const U8Node *nodes, u32 nodeCount, char *stringTable, u16 *bucketHeads, u32 bucketCount, u16 *nextNode) {
    if (nodes == nullptr || stringTable == nullptr || bucketHeads == nullptr || nextNode == nullptr || bucketCount == 0) {
        return;
    }

    memset(bucketHeads, 0xFF, sizeof(u16) * bucketCount);
    memset(nextNode, 0xFF, sizeof(u16) * nodeCount);

    for (u32 nodeIdx = 1; nodeIdx < nodeCount; ++nodeIdx) {
        if (((nodes[nodeIdx].typeName >> 24) != 0))
            continue;
        const char *nodeName = stringTable + (nodes[nodeIdx].typeName & 0x00FFFFFF);
        if (nodeName == nullptr || nodeName[0] == '\0')
            continue;

        const u32 bucket = HashString(nodeName, false) & (bucketCount - 1);
        nextNode[nodeIdx] = bucketHeads[bucket];
        bucketHeads[bucket] = static_cast<u16>(nodeIdx);
    }
}

static void BuildArchiveBasenameLookup32(const U8Node *nodes, u32 nodeCount, char *stringTable, s32 *bucketHeads, u32 bucketCount, s32 *nextNode) {
    if (nodes == nullptr || stringTable == nullptr || bucketHeads == nullptr || nextNode == nullptr || bucketCount == 0) {
        return;
    }

    memset(bucketHeads, 0xFF, sizeof(s32) * bucketCount);
    memset(nextNode, 0xFF, sizeof(s32) * nodeCount);

    for (u32 nodeIdx = 1; nodeIdx < nodeCount; ++nodeIdx) {
        if (((nodes[nodeIdx].typeName >> 24) != 0))
            continue;
        const char *nodeName = stringTable + (nodes[nodeIdx].typeName & 0x00FFFFFF);
        if (nodeName == nullptr || nodeName[0] == '\0')
            continue;

        const u32 bucket = HashString(nodeName, false) & (bucketCount - 1);
        nextNode[nodeIdx] = bucketHeads[bucket];
        bucketHeads[bucket] = static_cast<s32>(nodeIdx);
    }
}

static u32 MatchArchiveBasenameOverride16(
  const U8Node *nodes, char *stringTable, const u16 *bucketHeads, const u16 *nextNode, u32 bucketCount, const char *basename, u16 entryIndex, u16 *nodeOverrideIndex) {
    if (nodes == nullptr || stringTable == nullptr || bucketHeads == nullptr || nextNode == nullptr || bucketCount == 0 || basename == nullptr || basename[0] == '\0' || nodeOverrideIndex == nullptr) {
        return 0;
    }

    const u32 bucket = HashString(basename, false) & (bucketCount - 1);
    u32 matchCount = 0;
    for (u16 nodeIdx = bucketHeads[bucket]; nodeIdx != kInvalidScratchIndex16; nodeIdx = nextNode[nodeIdx]) {
        const char *nodeName = stringTable + (nodes[nodeIdx].typeName & 0x00FFFFFF);
        if (strcmp(nodeName, basename) != 0)
            continue;

        // Matching nodes stay fan-out capable: a single basename override still patches every sibling file node.
        nodeOverrideIndex[nodeIdx] = entryIndex;
        ++matchCount;
    }
    return matchCount;
}

static u32 MatchArchiveBasenameOverride32(
  const U8Node *nodes, char *stringTable, const s32 *bucketHeads, const s32 *nextNode, u32 bucketCount, const char *basename, u16 entryIndex, u16 *nodeOverrideIndex) {
    if (nodes == nullptr || stringTable == nullptr || bucketHeads == nullptr || nextNode == nullptr || bucketCount == 0 || basename == nullptr || basename[0] == '\0' || nodeOverrideIndex == nullptr) {
        return 0;
    }

    const u32 bucket = HashString(basename, false) & (bucketCount - 1);
    u32 matchCount = 0;
    for (s32 nodeIdx = bucketHeads[bucket]; nodeIdx >= 0; nodeIdx = nextNode[nodeIdx]) {
        const char *nodeName = stringTable + (nodes[nodeIdx].typeName & 0x00FFFFFF);
        if (strcmp(nodeName, basename) != 0)
            continue;

        nodeOverrideIndex[nodeIdx] = entryIndex;
        ++matchCount;
    }
    return matchCount;
}

static void BuildArchiveFileSlotCapacities(const U8Node *nodes, u32 nodeCount, u32 archiveSize, u32 *fileOrder, u32 *slotCapacities) {
    if (nodes == nullptr || fileOrder == nullptr || slotCapacities == nullptr)
        return;

    memset(slotCapacities, 0, sizeof(u32) * nodeCount);
    u32 fileCount = 0;
    for (u32 nodeIdx = 1; nodeIdx < nodeCount; ++nodeIdx) {
        if (((nodes[nodeIdx].typeName >> 24) != 0))
            continue;
        fileOrder[fileCount++] = nodeIdx;
    }

    // U8 node order is not guaranteed to follow file payload order, so compute
    // in-place growth limits from a dataOffset-sorted work view.
    for (u32 i = 1; i < fileCount; ++i) {
        const u32 keyNode = fileOrder[i];
        const u32 keyOffset = nodes[keyNode].dataOffset;
        u32 insertIdx = i;
        while (insertIdx > 0) {
            const u32 prevNode = fileOrder[insertIdx - 1];
            if (nodes[prevNode].dataOffset <= keyOffset)
                break;
            fileOrder[insertIdx] = prevNode;
            --insertIdx;
        }
        fileOrder[insertIdx] = keyNode;
    }

    for (u32 i = 0; i < fileCount; ++i) {
        const u32 nodeIdx = fileOrder[i];
        const u32 currentOffset = nodes[nodeIdx].dataOffset;
        if (currentOffset >= archiveSize)
            continue;

        u32 slotEnd = archiveSize;
        if (i + 1 < fileCount) {
            const u32 nextOffset = nodes[fileOrder[i + 1]].dataOffset;
            if (nextOffset < currentOffset)
                continue;
            slotEnd = (nextOffset < archiveSize) ? nextOffset : archiveSize;
        }
        slotCapacities[nodeIdx] = slotEnd - currentOffset;
    }
}

static void RefreshOverrideCacheState() {
    char modFolder[OVERRIDE_MAX_PATH];
    modFolder[0] = '\0';
    const System *system = System::sInstance;
    if (system != nullptr) {
        const char *folder = system->GetModFolder();
        if (folder != nullptr && folder[0] != '\0')
            snprintf(modFolder, sizeof(modFolder), "%s", folder);
    }
    const bool looseOverridesEnabled = (Settings::Mgr::IsCreated() && Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_LOOSEARCHIVEOVERRIDES) == LOOSEARCHIVEOVERRIDES_ENABLED);

    if (!sOverrideCacheStateInitialized) {
        snprintf(sCachedModFolder, sizeof(sCachedModFolder), "%s", modFolder);
        sCachedLooseOverridesEnabled = looseOverridesEnabled;
        sOverrideCacheStateInitialized = true;
        return;
    }

    if (sCachedLooseOverridesEnabled != looseOverridesEnabled || strcmp(sCachedModFolder, modFolder) != 0) {
        FreeOverrideDatabase(sOverrideDatabase);
        sOverrideIndicesAttempted = false;
        sModsRootChecked = false;
        sModsRootPresent = false;
        snprintf(sModsRootPath, sizeof(sModsRootPath), "%s", kModsRoot);
        snprintf(sCachedModFolder, sizeof(sCachedModFolder), "%s", modFolder);
        sCachedLooseOverridesEnabled = looseOverridesEnabled;
    }
}

static bool AppendPath(char *path, u32 pathSize, u32 &pathLen, const char *name) {
    if (path == nullptr || pathSize == 0 || name == nullptr)
        return false;
    int written = 0;
    if (pathLen == 0) {
        written = snprintf(path, pathSize, "%s", name);
    } else {
        written = snprintf(path + pathLen, pathSize - pathLen, "/%s", name);
    }
    if (written <= 0)
        return false;
    // The traversal stack restores `pathLen`, so partial writes would corrupt later path reconstruction.
    if (pathLen + static_cast<u32>(written) >= pathSize)
        return false;
    pathLen += static_cast<u32>(written);
    return true;
}

static EGG::Heap *GetPersistentOverrideHeap(u32 requiredSize) {
    // The index is persistent for the process lifetime, so prefer large root
    // heaps over transient/archive-specific heaps. Falling back to the system
    // heap is still better than rebuilding the index every archive load.
    HeapCandidate candidates[3];
    candidates[0].heap = RKSystem::mInstance.EGGRootMEM2;
    candidates[0].reclaimedBytes = 0;
    candidates[1].heap = RKSystem::mInstance.EGGRootMEM1;
    candidates[1].reclaimedBytes = 0;
    candidates[2].heap = (System::sInstance != nullptr ? static_cast<EGG::Heap *>(System::sInstance->heap) : static_cast<EGG::Heap *>(nullptr));
    candidates[2].reclaimedBytes = 0;
    return FindHeapWithSpace(candidates, 3, requiredSize);
}

static bool ShouldProbeSDModsPath() {
    IO *io = IO::sInstance;
    if (io == nullptr)
        return false;
    // Hardware SD can use the active IO backend directly; Dolphin channel mode needs an explicit SD probe.
    if (io->type == IOType_SD)
        return true;
    if (io->type == IOType_DOLPHIN && IsNewChannel())
        return true;
    return false;
}

static bool GetSDModsRootPath(char *outPath, u32 outSize) {
    if (outPath == nullptr || outSize == 0)
        return false;

    const System *system = System::sInstance;
    if (system == nullptr)
        return false;

    const char *modFolder = system->GetModFolder();
    // No mod folder means there is no external loose-override root to resolve.
    if (modFolder == nullptr || modFolder[0] == '\0')
        return false;

    const int written = snprintf(outPath, outSize, "%s/Patches", modFolder);
    if (written <= 0 || static_cast<u32>(written) >= outSize)
        return false;
    return true;
}

static bool ModsRootExistsOnSD() {
    IO *io = IO::sInstance;
    if (io == nullptr)
        return false;
    if (!ShouldProbeSDModsPath())
        return false;

    char modsPath[OVERRIDE_MAX_PATH];
    if (!GetSDModsRootPath(modsPath, sizeof(modsPath)))
        return false;
    bool exists = false;
    if (io->type == IOType_SD) {
        exists = io->FolderExists(modsPath);
    } else {
        System *system = System::sInstance;
        if (system == nullptr)
            return false;
        // Dolphin channel mode is not backed by the main IO object, so probe through a stack SDIO instance.
        SDIO sdIo(IOType_SD, system->heap, system->taskThread);
        exists = sdIo.FolderExists(modsPath);
    }
    return exists;
}

static bool ResolveFSTDirByPath(const char *path, u32 entryCount, u32 &outIndex, u32 &outEnd) {
    if (path == nullptr || path[0] == '\0')
        return false;
    const s32 entryNum = DVD::ConvertPathToEntryNum(path);
    if (entryNum < 0)
        return false;
    if (static_cast<u32>(entryNum) >= entryCount) {
        return false;
    }
    const FSTEntry *entries = static_cast<const FSTEntry *>(OS::BootInfo::mInstance.FSTLocation);
    // The DVD scan walks a directory range directly, so `/patches` must resolve to a directory entry.
    if (!((entries[entryNum].typeName & 0xFF000000) != 0)) {
        return false;
    }
    outIndex = static_cast<u32>(entryNum);
    outEnd = entries[outIndex].size;
    return true;
}

static bool FindModsDirInFST(u32 &outIndex, u32 &outEnd) {
    if (OS::BootInfo::mInstance.FSTLocation == nullptr)
        return false;

    const FSTEntry *entries = static_cast<const FSTEntry *>(OS::BootInfo::mInstance.FSTLocation);
    const u32 entryCount = entries[0].size;
    if (entryCount == 0)
        return false;
    return ResolveFSTDirByPath(kModsRoot, entryCount, outIndex, outEnd);
}

static void InvalidateRange(void *addr, u32 size) {
    if (addr == nullptr || size == 0)
        return;
    const u32 start = reinterpret_cast<u32>(addr) & ~0x1F;
    const u32 end = nw4r::ut::RoundUp(reinterpret_cast<u32>(addr) + size, 0x20);
    OS::DCInvalidateRange(reinterpret_cast<void *>(start), end - start);
}

static bool ReadDVDFileRangeFromSource(const char *path, s32 sourceEntryNum, void *dest, u32 size, u32 offset = 0) {
    DVD::FileInfo info;
    if (!(sourceEntryNum >= 0 ? DVD::FastOpen(sourceEntryNum, &info) : DVD::Open(path, &info)))
        return false;
    if (offset > info.length || size > info.length - offset) {
        DVD::Close(&info);
        return false;
    }
    // External media reads can bypass the CPU cache; invalidate before the DMA-style read.
    InvalidateRange(dest, size);
    const s32 read = DVD::ReadPrio(&info, dest, static_cast<s32>(size), static_cast<s32>(offset), 2);
    DVD::Close(&info);
    return read == static_cast<s32>(size);
}

static bool ReadDVDFileFromSource(const char *path, s32 sourceEntryNum, u8 *&outData, u32 &outSize, EGG::Heap *heap, s32 alignment = 0x20) {
    outData = nullptr;
    outSize = 0;
    if (path == nullptr || path[0] == '\0' || heap == nullptr)
        return false;

    DVD::FileInfo info;
    if (!(sourceEntryNum >= 0 ? DVD::FastOpen(sourceEntryNum, &info) : DVD::Open(path, &info)))
        return false;
    if (info.length <= 0) {
        DVD::Close(&info);
        return false;
    }

    const u32 readSize = nw4r::ut::RoundUp(info.length, 0x20);
    u8 *data = EGG::Heap::alloc<u8>(readSize, alignment, heap);
    if (data == nullptr) {
        DVD::Close(&info);
        return false;
    }

    // DVD DMA transfers require a 32-byte length, even when the file itself is shorter.
    InvalidateRange(data, readSize);
    const s32 read = DVD::ReadPrio(&info, data, readSize, 0, 2);
    DVD::Close(&info);
    if (read < info.length) {
        EGG::Heap::free(data, heap);
        return false;
    }

    outData = data;
    outSize = static_cast<u32>(info.length);
    return true;
}

static bool ReadOpenedDVDFileRange(DVD::FileInfo &info, void *dest, u32 size, u32 offset) {
    InvalidateRange(dest, size);
    const s32 read = DVD::ReadPrio(&info, dest, static_cast<s32>(size), static_cast<s32>(offset), 2);
    return read == static_cast<s32>(size);
}

static bool BuildOverridePathWithRoot(const char *root, const char *name, const char *tag, char *outPath, u32 outSize) {
    if (root == nullptr || name == nullptr || outPath == nullptr || outSize == 0)
        return false;
    int written = 0;
    if (tag != nullptr && tag[0] != '\0') {
        written = snprintf(outPath, outSize, "%s/%s.%s", root, name, tag);
    } else {
        written = snprintf(outPath, outSize, "%s/%s", root, name);
    }
    if (written <= 0 || static_cast<u32>(written) >= outSize)
        return false;
    return true;
}

static bool ModsRootExists() {
    if (sModsRootChecked)
        return sModsRootPresent;

    // Probe once; DVD uses `/patches`, SD/Dolphin can resolve to the mod folder.
    sModsRootChecked = true;
    snprintf(sModsRootPath, sizeof(sModsRootPath), "%s", kModsRoot);
    u32 modsIndex = 0;
    u32 modsEnd = 0;
    sModsRootPresent = FindModsDirInFST(modsIndex, modsEnd);
    if (!sModsRootPresent) {
        // Disc FST lookup is preferred; SD probing is only the fallback path.
        sModsRootPresent = ModsRootExistsOnSD();
    }
    return sModsRootPresent;
}

// decodeSZS uses a signed output length.
static bool IsValidExpandSize(u32 size) {
    return size >= sizeof(ARC::Header) && size <= 0x7fffffffu;
}

static bool DecodeArchive(const u8 *src, u32 size, u8 *dest, u32 expandedSize) {
    u32 input = 0x10;
    u32 output = 0;
    while (output < expandedSize) {
        if (input >= size)
            return false;
        const u8 flags = src[input++];
        for (u32 mask = 0x80; mask && output < expandedSize; mask >>= 1) {
            if (flags & mask) {
                if (input >= size)
                    return false;
                dest[output++] = src[input++];
                continue;
            }

            if (size - input < 2)
                return false;
            const u32 pair = (src[input] << 8) | src[input + 1];
            input += 2;
            const u32 distance = (pair & 0xfff) + 1;
            u32 length = (pair >> 12) + 2;
            if (length == 2) {
                if (input >= size)
                    return false;
                length = src[input++] + 0x12;
            }
            if (distance > output || length > expandedSize - output)
                return false;
            // Yaz backreferences can overlap the bytes being written.
            for (u32 i = 0; i < length; ++i) {
                dest[output] = dest[output - distance];
                ++output;
            }
        }
    }
    return true;
}

static bool ReadCompressedOverrideDataRange(const char *fullPath, s32 sourceEntryNum, u32 dataOffset, void *dest, u32 size, u32 readOffset) {
    if (dest == nullptr || fullPath == nullptr || fullPath[0] == '\0')
        return false;

    EGG::Heap *heap = (System::sInstance != nullptr ? static_cast<EGG::Heap *>(System::sInstance->heap) : static_cast<EGG::Heap *>(nullptr));
    if (heap == nullptr)
        heap = RKSystem::mInstance.EGGRootMEM2;
    if (heap == nullptr)
        return false;

    u8 *compressed = nullptr;
    u32 compressedSize = 0;
    if (!ReadDVDFileFromSource(fullPath, sourceEntryNum, compressed, compressedSize, heap))
        return false;
    if (!(compressed != nullptr && compressedSize > 0x10 && ReadBE32(compressed) == kYaz0Magic)) {
        EGG::Heap::free(compressed, heap);
        return false;
    }

    const u32 decodedSize = ReadBE32(compressed + 4);
    if (!IsValidExpandSize(decodedSize) || decodedSize < dataOffset || readOffset > decodedSize - dataOffset || size > decodedSize - dataOffset - readOffset) {
        EGG::Heap::free(compressed, heap);
        return false;
    }

    u8 *decoded = EGG::Heap::alloc<u8>(decodedSize, 0x20, heap);
    if (decoded == nullptr) {
        EGG::Heap::free(compressed, heap);
        return false;
    }

    if (!DecodeArchive(compressed, compressedSize, decoded, decodedSize)) {
        EGG::Heap::free(decoded, heap);
        EGG::Heap::free(compressed, heap);
        return false;
    }
    memcpy(dest, decoded + dataOffset + readOffset, size);
    EGG::Heap::free(decoded, heap);
    EGG::Heap::free(compressed, heap);
    return true;
}

static bool ReadOverrideDataRange(u32 sourcePathOffset, s32 sourceEntryNum, u16 flags, u32 dataOffset, void *dest, u32 size, u32 readOffset) {
    if (!ModsRootExists())
        return false;
    char fullPath[OVERRIDE_MAX_PATH];
    if (!BuildOverridePathWithRoot(
          kModsRoot, sActiveOverrideDatabase != nullptr ? GetPooledString(*sActiveOverrideDatabase, sourcePathOffset) : static_cast<const char *>(nullptr), nullptr, fullPath, sizeof(fullPath)))
        return false;

    if ((flags & OVERRIDEENTRYFLAG_SOURCE_YAZ0) != 0) {
        return ReadCompressedOverrideDataRange(fullPath, sourceEntryNum, dataOffset, dest, size, readOffset);
    }

    return ReadDVDFileRangeFromSource(fullPath, sourceEntryNum, dest, size, dataOffset + readOffset);
}

static bool SetTaggedOverrideEntry(
  OverrideDatabase &database, TaggedOverrideEntry &entry, u32 sourcePathOffset, s32 sourceEntryNum, u32 matchPathOffset, const char *matchRelativePath, u32 dataOffset, u32 size, u16 extraFlags) {
    char decodedPath[OVERRIDE_MAX_PATH];
    char strippedName[OVERRIDE_MAX_PATH];
    char archiveTagLower[OVERRIDE_MAX_NAME];
    bool isDelete = false;
    if (!DecodeOverrideRelativePath(decodedPath, sizeof(decodedPath), matchRelativePath)
      || !ExtractTaggedOverrideMetadata(decodedPath, strippedName, sizeof(strippedName), archiveTagLower, sizeof(archiveTagLower), isDelete)) {
        return false;
    }

    u16 tagId = 0;
    if (!GetTagIdForName(database, archiveTagLower, tagId))
        return false;

    entry.sourcePathOffset = sourcePathOffset;
    entry.sourceEntryNum = sourceEntryNum;
    entry.matchPathOffset = matchPathOffset;
    entry.dataOffset = dataOffset;
    entry.size = size;
    entry.tagId = tagId;
    entry.flags = (strchr(strippedName, '/') != nullptr) ? OVERRIDEENTRYFLAG_HAS_SUBPATH : OVERRIDEENTRYFLAG_NONE;
    if (isDelete)
        entry.flags |= OVERRIDEENTRYFLAG_IS_DELETE;
    entry.flags = static_cast<u16>(entry.flags | extraFlags);
    return true;
}

static bool FillTaggedOverrideEntry(
  OverrideDatabase &database, TaggedOverrideEntry &entry, const char *sourceRelativePath, const char *matchRelativePath, s32 sourceEntryNum, u32 dataOffset, u32 size, u16 extraFlags = 0) {
    u32 sourcePathOffset = 0;
    u32 matchPathOffset = 0;
    if (!AddRelativePathToPool(database, sourceRelativePath, sourcePathOffset))
        return false;
    if (strcmp(sourceRelativePath, matchRelativePath) == 0) {
        matchPathOffset = sourcePathOffset;
    } else if (!AddRelativePathToPool(database, matchRelativePath, matchPathOffset)) {
        return false;
    }

    return SetTaggedOverrideEntry(database, entry, sourcePathOffset, sourceEntryNum, matchPathOffset, matchRelativePath, dataOffset, size, extraFlags);
}

static bool FillWholeFileOverrideEntry(OverrideDatabase &database, WholeFileOverrideEntry &entry, const char *relativePath, s32 sourceEntryNum) {
    const char *basename = FindBasename(relativePath);
    if (basename == nullptr || basename[0] == '\0')
        return false;

    u32 sourcePathOffset = 0;
    if (!AddRelativePathToPool(database, relativePath, sourcePathOffset))
        return false;

    entry.sourcePathOffset = sourcePathOffset;
    entry.sourceEntryNum = sourceEntryNum;
    entry.basenameHash = HashString(basename, true);
    return true;
}

struct BRSAROverrideLayout {
    u32 fileSize;
    u32 waveOffset;
    u32 waveSize;
};

static void SetBRSAROverrideEntry(BRSAROverrideSlot &entry, u32 sourcePathOffset, s32 sourceEntryNum, u8 type, u32 dataOffset, u32 size, u16 flags) {
    entry.sourcePathOffset = sourcePathOffset;
    entry.sourceEntryNum = sourceEntryNum;
    entry.dataOffset = dataOffset;
    entry.type = type;
    entry.flags = flags;
    entry.size = size;
    entry.fileDataSize = 0;
    entry.waveDataOffset = 0;
    entry.waveDataSize = 0;
    entry.layoutState = 0;
}

static bool FillBRSAROverrideEntry(OverrideDatabase &database, BRSAROverrideSlot &entry, const char *relativePath, s32 sourceEntryNum, u8 type, u32 dataOffset, u32 size, u16 flags = 0) {
    u32 sourcePathOffset = 0;
    if (!AddRelativePathToPool(database, relativePath, sourcePathOffset))
        return false;

    SetBRSAROverrideEntry(entry, sourcePathOffset, sourceEntryNum, type, dataOffset, size, flags);
    return true;
}

static bool CanAddEntry(u32 maxCount, u32 &count, bool &truncated) {
    if (count >= maxCount) {
        truncated = true;
        return false;
    }
    return true;
}

struct ParsedScannedOverride {
    bool isTagged;
    bool isWholeFile;
    bool isBRSAR;
    u32 brsarFileId;
    u8 brsarType;
    char strippedName[OVERRIDE_MAX_PATH];
    char archiveTagLower[OVERRIDE_MAX_NAME];
    bool isDelete;
    const char *basename;
};

static bool ParseScannedOverride(const char *relativePath, ParsedScannedOverride &out) {
    memset(&out, 0, sizeof(out));
    if (relativePath == nullptr)
        return false;
    if (strlen(relativePath) >= OVERRIDE_MAX_PATH)
        return false;

    out.basename = FindBasename(relativePath);
    if (out.basename[0] == '\0')
        return false;

    if (TryParseBRSAROverride(relativePath, out.brsarFileId, out.brsarType)) {
        if (out.brsarFileId >= kBRSAROverrideSlotCount)
            return false;
        out.isBRSAR = true;
        return true;
    }

    out.isTagged = TryParseArchiveTag(relativePath, out.strippedName, sizeof(out.strippedName), out.archiveTagLower, sizeof(out.archiveTagLower));
    if (out.isTagged) {
        char voiceName[OVERRIDE_MAX_PATH];
        ToLowerCopy(voiceName, FindBasename(out.strippedName), sizeof(voiceName));
        if (strncmp(voiceName, "grp_vo_", 7) == 0 && (EndsWithIgnoreCase(voiceName, ".brwsd") || EndsWithIgnoreCase(voiceName, ".brbnk"))) {
            out.isTagged = false;
            out.isWholeFile = true;
            return true;
        }
        out.isDelete = StripDeleteSuffixInPlace(out.strippedName);
        if (out.strippedName[0] == '\0')
            return false;
        // Reject loose raw-file overrides for these resource types, even if they target an archive member.
        if ((EndsWithIgnoreCase(out.strippedName, ".kcl") || EndsWithIgnoreCase(out.strippedName, ".kmp") || EndsWithIgnoreCase(out.strippedName, ".slt")))
            return false;
        return true;
    }

    if ((EndsWithIgnoreCase(out.basename, ".kcl") || EndsWithIgnoreCase(out.basename, ".kmp") || EndsWithIgnoreCase(out.basename, ".slt")))
        return false;

    out.isWholeFile = true;
    return true;
}

static void AddParsedTaggedEntry(ScanBuildState &state, u32 maxCount, const char *relativePath, s32 sourceEntryNum, u32 size, const ParsedScannedOverride &parsed) {
    if (!CanAddEntry(maxCount, state.taggedCount, state.taggedTruncated))
        return;
    if (state.taggedEntries != nullptr) {
        if (!FillTaggedOverrideEntry(*state.database, state.taggedEntries[state.taggedCount], relativePath, relativePath, sourceEntryNum, 0, size)) {
            state.taggedTruncated = true;
            return;
        }
    }
    state.stringBytes += static_cast<u32>(strlen(relativePath)) + 1;
    state.tagStringBytes += static_cast<u32>(strlen(parsed.archiveTagLower)) + 1;
    ++state.taggedCount;
}

static s32 CompareBRSAROverrideCandidates(u8 lhsType, const char *lhsPath, u8 rhsType, const char *rhsPath) {
    const s32 priorityCompare = CompareSourcePathPriorityForFirstWins(lhsPath, rhsPath);
    if (priorityCompare != 0)
        return priorityCompare;

    if (lhsType < rhsType)
        return -1;
    if (lhsType > rhsType)
        return 1;
    if (lhsPath == nullptr || rhsPath == nullptr)
        return 0;
    return strcmp(lhsPath, rhsPath);
}

static void AddParsedWholeFileEntry(ScanBuildState &state, u32 maxCount, const char *relativePath, s32 sourceEntryNum) {
    if (!CanAddEntry(maxCount, state.wholeFileCount, state.wholeFileTruncated))
        return;

    if (state.wholeFileEntries != nullptr) {
        if (!FillWholeFileOverrideEntry(*state.database, state.wholeFileEntries[state.wholeFileCount], relativePath, sourceEntryNum)) {
            state.wholeFileTruncated = true;
            return;
        }
    }
    state.stringBytes += static_cast<u32>(strlen(relativePath)) + 1;
    ++state.wholeFileCount;
}

static void AddParsedBRSAROverrideEntry(ScanBuildState &state, u32 maxCount, const char *relativePath, s32 sourceEntryNum, u32 size, const ParsedScannedOverride &parsed) {
    const u32 fileId = parsed.brsarFileId;
    const u8 type = parsed.brsarType;
    bool isNewSlot = false;
    if (state.brsarSlots == nullptr) {
        if (state.brsarSlotOccupied == nullptr)
            return;
        if (state.brsarSlotOccupied[fileId] == 0) {
            if (!CanAddEntry(maxCount, state.brsarCount, state.brsarTruncated))
                return;
            state.brsarSlotOccupied[fileId] = 1;
            ++state.brsarCount;
        }
    } else {
        BRSAROverrideSlot &slot = state.brsarSlots[fileId];
        isNewSlot = slot.sourcePathOffset == kInvalidPoolOffset;
        if (isNewSlot) {
            if (!CanAddEntry(maxCount, state.brsarCount, state.brsarTruncated))
                return;
        } else {
            const char *existingPath = (sActiveOverrideDatabase != nullptr ? GetPooledString(*sActiveOverrideDatabase, slot.sourcePathOffset) : static_cast<const char *>(nullptr));
            if (CompareBRSAROverrideCandidates(type, relativePath, slot.type, existingPath) >= 0) {
                state.stringBytes += static_cast<u32>(strlen(relativePath)) + 1;
                return;
            }
        }

        if (!FillBRSAROverrideEntry(*state.database, slot, relativePath, sourceEntryNum, type, 0, size)) {
            state.brsarTruncated = true;
            return;
        }
        if (isNewSlot)
            ++state.brsarCount;
    }

    state.stringBytes += static_cast<u32>(strlen(relativePath)) + 1;
}

static void AddScannedEntry(ScanBuildState &state, u32 maxTaggedCount, u32 maxWholeFileCount, u32 maxBRSARCount, const char *relativePath, s32 sourceEntryNum, u32 size) {
    ParsedScannedOverride parsed;
    if (!ParseScannedOverride(relativePath, parsed))
        return;

    if (parsed.isBRSAR) {
        AddParsedBRSAROverrideEntry(state, maxBRSARCount, relativePath, sourceEntryNum, size, parsed);
    } else if (parsed.isTagged) {
        AddParsedTaggedEntry(state, maxTaggedCount, relativePath, sourceEntryNum, size, parsed);
    } else if (parsed.isWholeFile) {
        AddParsedWholeFileEntry(state, maxWholeFileCount, relativePath, sourceEntryNum);
    }
}

static bool TryParseModdingArchiveName(const char *relativePath, char *archiveTagLower, u32 archiveTagLowerSize) {
    if (archiveTagLower == nullptr || archiveTagLowerSize == 0)
        return false;
    archiveTagLower[0] = '\0';

    const char *basename = FindBasename(relativePath);
    if (basename == nullptr || basename[0] == '\0' || !EndsWithIgnoreCase(basename, ".szs"))
        return false;

    const char *extDot = FindLastChar(basename, '.');
    if (extDot == nullptr || extDot == basename)
        return false;

    const char *tagDot = nullptr;
    for (const char *cursor = basename; cursor < extDot; ++cursor) {
        if (*cursor == '.')
            tagDot = cursor;
    }
    if (tagDot == nullptr || tagDot == basename || tagDot + 1 >= extDot)
        return false;

    const u32 tagLen = static_cast<u32>(extDot - (tagDot + 1));
    if (tagLen + 1 > archiveTagLowerSize)
        return false;

    memcpy(archiveTagLower, tagDot + 1, tagLen);
    archiveTagLower[tagLen] = '\0';
    ToLowerInPlace(archiveTagLower);
    return archiveTagLower[0] != '\0';
}

static bool BuildTaggedPathFromArchiveMember(const char *memberPath, const char *archiveTagLower, char *outPath, u32 outPathSize) {
    if (memberPath == nullptr || memberPath[0] == '\0' || archiveTagLower == nullptr || archiveTagLower[0] == '\0' || outPath == nullptr || outPathSize == 0)
        return false;
    outPath[0] = '\0';

    const char *basename = FindBasename(memberPath);
    if (basename == nullptr || basename[0] == '\0')
        return false;

    u32 writeIdx = 0;
    const char *segmentStart = memberPath;
    const char *slash = strchr(segmentStart, '/');
    while (slash != nullptr) {
        const u32 segmentLen = static_cast<u32>(slash - segmentStart);
        if (segmentLen == 0)
            return false;
        if (writeIdx + segmentLen + 2 >= outPathSize)
            return false;

        outPath[writeIdx++] = '[';
        memcpy(outPath + writeIdx, segmentStart, segmentLen);
        writeIdx += segmentLen;
        outPath[writeIdx++] = ']';

        segmentStart = slash + 1;
        slash = strchr(segmentStart, '/');
    }

    const int written = snprintf(outPath + writeIdx, outPathSize - writeIdx, "%s.%s", basename, archiveTagLower);
    if (written <= 0 || writeIdx + static_cast<u32>(written) >= outPathSize)
        return false;
    return true;
}

static void AddBundledTaggedEntry(
  ScanBuildState &state, u32 maxTaggedCount, u32 bundleSourcePathOffset, s32 sourceEntryNum, const char *matchRelativePath, u32 dataOffset, u32 size, const char *archiveTagLower, u16 sourceFlags) {
    if (!CanAddEntry(maxTaggedCount, state.taggedCount, state.taggedTruncated))
        return;
    if (state.taggedEntries != nullptr) {
        u32 matchPathOffset = 0;
        if (!AddRelativePathToPool(*state.database, matchRelativePath, matchPathOffset)
          || !SetTaggedOverrideEntry(
            *state.database, state.taggedEntries[state.taggedCount], bundleSourcePathOffset, sourceEntryNum, matchPathOffset, matchRelativePath, dataOffset, size, sourceFlags)) {
            state.taggedTruncated = true;
            return;
        }
    }

    state.stringBytes += static_cast<u32>(strlen(matchRelativePath)) + 1;
    state.tagStringBytes += static_cast<u32>(strlen(archiveTagLower)) + 1;
    ++state.taggedCount;
}

static void AddBundledBRSAROverrideEntry(
  ScanBuildState &state, u32 maxCount, u32 bundleSourcePathOffset, s32 sourceEntryNum, const char *bundleRelativePath, u32 dataOffset, u32 size, const ParsedScannedOverride &parsed, u16 sourceFlags) {
    const u32 fileId = parsed.brsarFileId;
    const u8 type = parsed.brsarType;
    bool isNewSlot = false;
    if (state.brsarSlots == nullptr) {
        if (state.brsarSlotOccupied == nullptr)
            return;
        if (state.brsarSlotOccupied[fileId] == 0) {
            if (!CanAddEntry(maxCount, state.brsarCount, state.brsarTruncated))
                return;
            state.brsarSlotOccupied[fileId] = 1;
            ++state.brsarCount;
        }
    } else {
        BRSAROverrideSlot &slot = state.brsarSlots[fileId];
        isNewSlot = slot.sourcePathOffset == kInvalidPoolOffset;
        if (isNewSlot) {
            if (!CanAddEntry(maxCount, state.brsarCount, state.brsarTruncated))
                return;
        } else {
            const char *existingPath = (sActiveOverrideDatabase != nullptr ? GetPooledString(*sActiveOverrideDatabase, slot.sourcePathOffset) : static_cast<const char *>(nullptr));
            if (CompareBRSAROverrideCandidates(type, bundleRelativePath, slot.type, existingPath) >= 0) {
                state.stringBytes += static_cast<u32>(strlen(bundleRelativePath)) + 1;
                return;
            }
        }

        SetBRSAROverrideEntry(slot, bundleSourcePathOffset, sourceEntryNum, type, dataOffset, size, sourceFlags);
        if (isNewSlot)
            ++state.brsarCount;
    }
}

static void AddModdingArchiveMember(ScanBuildState &state, u32 maxTaggedCount, u32 maxBRSARCount, u32 bundleSourcePathOffset, s32 sourceEntryNum, const char *bundleRelativePath,
  const char *archiveTagLower, const char *memberPath, u32 dataOffset, u32 size, u16 sourceFlags) {
    if (memberPath == nullptr || memberPath[0] == '\0' || dataOffset == 0)
        return;

    if (strcmp(archiveTagLower, "revo_kart") == 0) {
        ParsedScannedOverride parsed;
        if (ParseScannedOverride(memberPath, parsed) && parsed.isBRSAR) {
            AddBundledBRSAROverrideEntry(state, maxBRSARCount, bundleSourcePathOffset, sourceEntryNum, bundleRelativePath, dataOffset, size, parsed, sourceFlags);
            return;
        }
    }

    if ((EndsWithIgnoreCase(memberPath, ".kcl") || EndsWithIgnoreCase(memberPath, ".kmp") || EndsWithIgnoreCase(memberPath, ".slt")))
        return;

    char matchPath[OVERRIDE_MAX_PATH];
    if (!BuildTaggedPathFromArchiveMember(memberPath, archiveTagLower, matchPath, sizeof(matchPath)))
        return;
    AddBundledTaggedEntry(state, maxTaggedCount, bundleSourcePathOffset, sourceEntryNum, matchPath, dataOffset, size, archiveTagLower, sourceFlags);
}

static bool HasValidArchiveHeader(const u8 *data, u32 size) {
    if (size < sizeof(ARC::Header) || ReadBE32(data) != kU8Magic)
        return false;

    const u32 nodeOffset = ReadBE32(data + 4);
    const u32 nodeSize = ReadBE32(data + 8);
    const u32 fileOffset = ReadBE32(data + 12);
    return nodeOffset >= sizeof(ARC::Header) && nodeOffset <= fileOffset && fileOffset <= size && nodeSize >= sizeof(U8Node) && nodeSize <= fileOffset - nodeOffset;
}

static bool HasValidArchiveNodes(const u8 *nodes, u32 nodeSize, u32 fileOffset, u32 size) {
    const u32 count = ReadBE32(nodes + 8);
    if (nodes[0] != 1 || count == 0 || count > nodeSize / sizeof(U8Node))
        return false;

    const u32 names = count * sizeof(U8Node);
    // Every referenced name must reach a terminator within the string table.
    while (nodeSize > names && nodes[nodeSize - 1] != 0) --nodeSize;
    for (u32 i = 0; i < count; ++i) {
        const u8 *node = nodes + i * sizeof(U8Node);
        if ((ReadBE32(node) & 0xffffff) >= nodeSize - names)
            return false;
        const u32 offset = ReadBE32(node + 4);
        const u32 length = ReadBE32(node + 8);
        if (node[0] == 1) {
            // Legacy tracks can have overlapping directory ranges and omit "." from parent indices.
            if ((i == 0 ? offset != 0 : offset >= i) || length <= i || length > count)
                return false;
        } else if (node[0] != 0 || (length != 0 && offset < fileOffset) || offset > size || length > size - offset)
            return false;
    }
    return true;
}

static bool IsValidArchive(const u8 *data, u32 size) {
    return data != nullptr && HasValidArchiveHeader(data, size) && HasValidArchiveNodes(data + ReadBE32(data + 4), ReadBE32(data + 8), ReadBE32(data + 12), size);
}

static bool ScanModdingArchiveFile(ScanBuildState &state, u32 maxTaggedCount, u32 maxBRSARCount, const char *relativePath, s32 sourceEntryNum, u32 fileSize) {
    char archiveTagLower[OVERRIDE_MAX_NAME];
    if (!TryParseModdingArchiveName(relativePath, archiveTagLower, sizeof(archiveTagLower)))
        return false;

    char fullPath[OVERRIDE_MAX_PATH];
    if (!BuildOverridePathWithRoot(kModsRoot, relativePath, nullptr, fullPath, sizeof(fullPath)))
        return false;

    EGG::Heap *heap = (System::sInstance != nullptr ? static_cast<EGG::Heap *>(System::sInstance->heap) : static_cast<EGG::Heap *>(nullptr));
    if (heap == nullptr)
        heap = RKSystem::mInstance.EGGRootMEM2;
    if (heap == nullptr)
        return false;

    u8 headerBytes[0x20] __attribute__((aligned(32)));
    if (fileSize < sizeof(headerBytes) || !ReadDVDFileRangeFromSource(fullPath, sourceEntryNum, headerBytes, sizeof(headerBytes))) {
        return false;
    }

    u8 *decodedArchive = nullptr;
    u32 archiveSize = fileSize;
    u16 sourceFlags = 0;
    const u8 *archiveBytes = nullptr;
    if (ReadBE32(headerBytes) == kYaz0Magic) {
        u8 *compressed = nullptr;
        u32 compressedSize = 0;
        if (!ReadDVDFileFromSource(fullPath, sourceEntryNum, compressed, compressedSize, heap))
            return false;
        if (!(compressed != nullptr && compressedSize > 0x10 && ReadBE32(compressed) == kYaz0Magic)) {
            EGG::Heap::free(compressed, heap);
            return false;
        }

        archiveSize = ReadBE32(compressed + 4);
        if (!IsValidExpandSize(archiveSize)) {
            EGG::Heap::free(compressed, heap);
            return false;
        }

        decodedArchive = EGG::Heap::alloc<u8>(archiveSize, 0x20, heap);
        if (decodedArchive == nullptr) {
            EGG::Heap::free(compressed, heap);
            return false;
        }

        if (!DecodeArchive(compressed, compressedSize, decodedArchive, archiveSize)) {
            EGG::Heap::free(decodedArchive, heap);
            EGG::Heap::free(compressed, heap);
            return false;
        }
        EGG::Heap::free(compressed, heap);
        memcpy(headerBytes, decodedArchive, sizeof(headerBytes));
        archiveBytes = decodedArchive;
        sourceFlags = OVERRIDEENTRYFLAG_SOURCE_YAZ0;
    } else if (ReadBE32(headerBytes) == kU8Magic) {
        archiveBytes = nullptr;
    } else {
        return false;
    }

    if (!HasValidArchiveHeader(headerBytes, archiveSize)) {
        if (decodedArchive != nullptr)
            EGG::Heap::free(decodedArchive, heap);
        return false;
    }

    const u32 nodeOffset = ReadBE32(headerBytes + 4);
    const u32 combinedNodeSize = ReadBE32(headerBytes + 8);
    u8 *meta = EGG::Heap::alloc<u8>(combinedNodeSize, 0x20, heap);
    if (meta == nullptr) {
        if (decodedArchive != nullptr)
            EGG::Heap::free(decodedArchive, heap);
        return false;
    }
    if (archiveBytes != nullptr) {
        memcpy(meta, archiveBytes + nodeOffset, combinedNodeSize);
    } else {
        if (!ReadDVDFileRangeFromSource(fullPath, sourceEntryNum, meta, combinedNodeSize, nodeOffset)) {
            EGG::Heap::free(meta, heap);
            return false;
        }
    }

    if (!HasValidArchiveNodes(meta, combinedNodeSize, ReadBE32(headerBytes + 12), archiveSize)) {
        EGG::Heap::free(meta, heap);
        if (decodedArchive != nullptr)
            EGG::Heap::free(decodedArchive, heap);
        return false;
    }

    const U8Node *nodes = reinterpret_cast<const U8Node *>(meta);
    const u32 nodeCount = nodes[0].dataSize;
    const char *stringTable = reinterpret_cast<const char *>(nodes + nodeCount);
    const u32 stringTableSize = combinedNodeSize - sizeof(U8Node) * nodeCount;

    u32 bundleSourcePathOffset = kInvalidPoolOffset;
    if (state.database != nullptr && !AddRelativePathToPool(*state.database, relativePath, bundleSourcePathOffset)) {
        state.taggedTruncated = true;
        state.brsarTruncated = true;
        EGG::Heap::free(meta, heap);
        if (decodedArchive != nullptr)
            EGG::Heap::free(decodedArchive, heap);
        return true;
    }
    state.stringBytes += static_cast<u32>(strlen(relativePath)) + 1;

    struct DirStackEntry {
        u32 endIndex;
        u32 prevLen;
    };

    DirStackEntry stack[32];
    u32 depth = 0;
    char memberPath[OVERRIDE_MAX_PATH];
    u32 memberPathLen = 0;
    memberPath[0] = '\0';

    for (u32 i = 1; i < nodeCount && !(state.taggedCount >= maxTaggedCount && state.wholeFileCount >= 0 && state.brsarCount >= maxBRSARCount); ++i) {
        while (depth > 0 && i >= stack[depth - 1].endIndex) {
            memberPathLen = stack[depth - 1].prevLen;
            memberPath[memberPathLen] = '\0';
            --depth;
        }

        const U8Node &node = nodes[i];
        const u32 nameOffset = (node.typeName & 0x00FFFFFF);
        if (nameOffset >= stringTableSize)
            continue;

        const char *name = stringTable + nameOffset;
        if (name == nullptr || name[0] == '\0')
            continue;

        if (((node.typeName >> 24) != 0)) {
            if (depth >= 32)
                continue;
            const u32 prevLen = memberPathLen;
            if (!AppendPath(memberPath, sizeof(memberPath), memberPathLen, name)) {
                memberPathLen = prevLen;
                memberPath[memberPathLen] = '\0';
                continue;
            }
            stack[depth].endIndex = node.dataSize <= nodeCount ? node.dataSize : nodeCount;
            stack[depth].prevLen = prevLen;
            ++depth;
            continue;
        }

        char logicalPath[OVERRIDE_MAX_PATH];
        int relWritten = 0;
        if (memberPathLen > 0) {
            relWritten = snprintf(logicalPath, sizeof(logicalPath), "%s/%s", memberPath, name);
        } else {
            relWritten = snprintf(logicalPath, sizeof(logicalPath), "%s", name);
        }
        if (relWritten <= 0 || static_cast<u32>(relWritten) >= sizeof(logicalPath))
            continue;
        if (node.dataOffset + node.dataSize > archiveSize || node.dataOffset < sizeof(headerBytes))
            continue;

        AddModdingArchiveMember(state, maxTaggedCount, maxBRSARCount, bundleSourcePathOffset, sourceEntryNum, relativePath, archiveTagLower, logicalPath, node.dataOffset, node.dataSize, sourceFlags);
    }

    EGG::Heap::free(meta, heap);
    if (decodedArchive != nullptr)
        EGG::Heap::free(decodedArchive, heap);
    return true;
}

static void ScanModsDirDVD(ScanBuildState &state, u32 maxTaggedCount, u32 maxWholeFileCount, u32 maxBRSARCount) {
    u32 modsIndex = 0;
    u32 modsEnd = 0;
    if (!FindModsDirInFST(modsIndex, modsEnd))
        return;

    snprintf(sModsRootPath, sizeof(sModsRootPath), "%s", kModsRoot);
    sModsRootPresent = true;

    const FSTEntry *fst = static_cast<const FSTEntry *>(OS::BootInfo::mInstance.FSTLocation);
    const u32 entryCount = fst[0].size;
    if (modsIndex >= entryCount || modsEnd > entryCount || modsEnd <= modsIndex) {
        return;
    }
    const char *stringTable = reinterpret_cast<const char *>(fst) + (entryCount * sizeof(FSTEntry));

    struct DirStackEntry {
        u32 endIndex;
        u32 prevLen;
    };

    DirStackEntry stack[32];
    u32 depth = 0;
    char relPath[OVERRIDE_MAX_PATH];
    u32 relLen = 0;
    relPath[0] = '\0';

    // Walk the `/patches` FST subtree with a fixed stack and path buffer.
    for (u32 i = modsIndex + 1; i < modsEnd && !(state.taggedCount >= maxTaggedCount && state.wholeFileCount >= maxWholeFileCount && state.brsarCount >= maxBRSARCount); ++i) {
        while (depth > 0 && i >= stack[depth - 1].endIndex) {
            relLen = stack[depth - 1].prevLen;
            relPath[relLen] = '\0';
            --depth;
        }

        const FSTEntry &entry = fst[i];
        const char *name = stringTable + (entry.typeName & 0x00FFFFFF);
        if (name == nullptr || name[0] == '\0')
            continue;

        if (((entry.typeName & 0xFF000000) != 0)) {
            if (depth >= 32) {
                // The scan stays non-recursive and fixed-memory; over-deep trees are skipped rather than overflowing.
                continue;
            }
            const u32 prevLen = relLen;
            if (!AppendPath(relPath, sizeof(relPath), relLen, name)) {
                relLen = prevLen;
                relPath[relLen] = '\0';
                continue;
            }
            stack[depth].endIndex = entry.size;
            stack[depth].prevLen = prevLen;
            ++depth;
            continue;
        }

        char relativePath[OVERRIDE_MAX_PATH];
        int relWritten = 0;
        if (relLen > 0) {
            relWritten = snprintf(relativePath, sizeof(relativePath), "%s/%s", relPath, name);
        } else {
            relWritten = snprintf(relativePath, sizeof(relativePath), "%s", name);
        }
        if (relWritten <= 0 || static_cast<u32>(relWritten) >= sizeof(relativePath)) {
            continue;
        }

        if (ScanModdingArchiveFile(state, maxTaggedCount, maxBRSARCount, relativePath, static_cast<s32>(i), entry.size)) {
            continue;
        }
        AddScannedEntry(state, maxTaggedCount, maxWholeFileCount, maxBRSARCount, relativePath, static_cast<s32>(i), entry.size);
    }
}

static void ScanModsDirFromSDIO(SDIO &io, ScanBuildState &state, u32 maxTaggedCount, u32 maxWholeFileCount, u32 maxBRSARCount) {
    char modsPath[OVERRIDE_MAX_PATH];
    if (!GetSDModsRootPath(modsPath, sizeof(modsPath)))
        return;
    if (!io.OpenFolderStream(modsPath))
        return;
    snprintf(sModsRootPath, sizeof(sModsRootPath), "%s", modsPath);

    char fileName[OVERRIDE_MAX_PATH];
    bool isDirectory = false;
    while (!(state.taggedCount >= maxTaggedCount && state.wholeFileCount >= maxWholeFileCount && state.brsarCount >= maxBRSARCount) && io.ReadFolderEntry(fileName, sizeof(fileName), isDirectory)) {
        if (isDirectory || fileName[0] == '\0')
            continue;

        ParsedScannedOverride parsed;
        const bool parsedEntry = ParseScannedOverride(fileName, parsed);
        char archiveTagLower[OVERRIDE_MAX_NAME];
        const bool isModdingArchive = TryParseModdingArchiveName(fileName, archiveTagLower, sizeof(archiveTagLower));
        if (!parsedEntry && !isModdingArchive)
            continue;

        u32 fileSize = 0;
        const bool needsFileSize = isModdingArchive || (state.database != nullptr && parsedEntry && (parsed.isTagged || parsed.isBRSAR));
        if (needsFileSize) {
            char sdPath[OVERRIDE_MAX_PATH];
            const int written = snprintf(sdPath, sizeof(sdPath), "%s/%s", modsPath, fileName);
            if (written <= 0 || static_cast<u32>(written) >= sizeof(sdPath) || !io.OpenFile(sdPath, FILE_MODE_READ)) {
                continue;
            }

            const s32 openedFileSize = io.GetFileSize();
            io.Close();
            if (openedFileSize < 0)
                continue;
            fileSize = static_cast<u32>(openedFileSize);
        }

        if (isModdingArchive && ScanModdingArchiveFile(state, maxTaggedCount, maxBRSARCount, fileName, kInvalidDVDEntryNum, fileSize)) {
            continue;
        }
        AddScannedEntry(state, maxTaggedCount, maxWholeFileCount, maxBRSARCount, fileName, kInvalidDVDEntryNum, fileSize);
    }
    io.CloseFolderStream();
}

static void ScanModsDirSD(ScanBuildState &state, u32 maxTaggedCount, u32 maxWholeFileCount, u32 maxBRSARCount) {
    IO *io = IO::sInstance;
    if (io == nullptr)
        return;
    if (!ShouldProbeSDModsPath())
        return;

    if (io->type == IOType_SD) {
        ScanModsDirFromSDIO(*static_cast<SDIO *>(io), state, maxTaggedCount, maxWholeFileCount, maxBRSARCount);
        return;
    }

    System *system = System::sInstance;
    if (system == nullptr)
        return;

    SDIO sdIo(IOType_SD, system->heap, system->taskThread);
    ScanModsDirFromSDIO(sdIo, state, maxTaggedCount, maxWholeFileCount, maxBRSARCount);
}

static void ScanModsDir(ScanBuildState &state, u32 maxTaggedCount, u32 maxWholeFileCount, u32 maxBRSARCount) {
    if (!ModsRootExists())
        return;

    IO *io = IO::sInstance;
    if (io != nullptr && ShouldProbeSDModsPath()) {
        // Prefer SD when available so loose files can change without rebuilding the disc image.
        ScanModsDirSD(state, maxTaggedCount, maxWholeFileCount, maxBRSARCount);
        return;
    }

    // Otherwise walk the baked-in `/patches` subtree from the DVD FST.
    ScanModsDirDVD(state, maxTaggedCount, maxWholeFileCount, maxBRSARCount);
}

static int CompareWholeFileEntries(const void *left, const void *right) {
    const WholeFileOverrideEntry &lhs = *static_cast<const WholeFileOverrideEntry *>(left);
    const WholeFileOverrideEntry &rhs = *static_cast<const WholeFileOverrideEntry *>(right);
    if (lhs.basenameHash < rhs.basenameHash)
        return -1;
    if (lhs.basenameHash > rhs.basenameHash)
        return 1;

    char lhsBasename[OVERRIDE_MAX_PATH];
    char rhsBasename[OVERRIDE_MAX_PATH];
    const bool lhsValid = GetWholeFileEntryBasenameLower(lhs, lhsBasename, sizeof(lhsBasename));
    const bool rhsValid = GetWholeFileEntryBasenameLower(rhs, rhsBasename, sizeof(rhsBasename));
    if (!lhsValid && !rhsValid)
        return 0;
    if (!lhsValid)
        return -1;
    if (!rhsValid)
        return 1;

    const s32 compare = strcmp(lhsBasename, rhsBasename);
    if (compare != 0)
        return compare;

    const char *lhsPath = (sActiveOverrideDatabase != nullptr ? GetPooledString(*sActiveOverrideDatabase, lhs.sourcePathOffset) : static_cast<const char *>(nullptr));
    const char *rhsPath = (sActiveOverrideDatabase != nullptr ? GetPooledString(*sActiveOverrideDatabase, rhs.sourcePathOffset) : static_cast<const char *>(nullptr));
    if (lhsPath == nullptr || rhsPath == nullptr)
        return 0;

    const s32 priorityCompare = CompareSourcePathPriorityForFirstWins(lhsPath, rhsPath);
    if (priorityCompare != 0)
        return priorityCompare;

    const size_t lhsLen = strlen(lhsPath);
    const size_t rhsLen = strlen(rhsPath);
    if (lhsLen < rhsLen)
        return -1;
    if (lhsLen > rhsLen)
        return 1;
    return strcmp(lhsPath, rhsPath);
}

static const WholeFileOverrideEntry *FindWholeFileOverride(const OverrideDatabase &database, const char *basenameLower) {
    if (database.wholeFileEntries == nullptr || database.wholeFileCount == 0 || basenameLower == nullptr || basenameLower[0] == '\0') {
        return nullptr;
    }

    const u32 basenameHash = HashString(basenameLower, true);
    u32 low = 0;
    u32 high = database.wholeFileCount;
    while (low < high) {
        const u32 mid = low + ((high - low) / 2);
        if (database.wholeFileEntries[mid].basenameHash < basenameHash) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }

    while (low < database.wholeFileCount && database.wholeFileEntries[low].basenameHash == basenameHash) {
        char entryBasename[OVERRIDE_MAX_PATH];
        if (GetWholeFileEntryBasenameLower(database.wholeFileEntries[low], entryBasename, sizeof(entryBasename)) && strcmp(entryBasename, basenameLower) == 0) {
            return &database.wholeFileEntries[low];
        }
        ++low;
    }
    return nullptr;
}

static BRSAROverrideSlot *FindBRSAROverrideSlot(u32 fileId) {
    if (sOverrideDatabase.brsarSlots == nullptr || sOverrideDatabase.brsarCount == 0 || fileId >= sOverrideDatabase.brsarSlotCount) {
        return nullptr;
    }

    BRSAROverrideSlot &slot = sOverrideDatabase.brsarSlots[fileId];
    if (slot.sourcePathOffset == kInvalidPoolOffset)
        return nullptr;
    return &slot;
}

static bool BRSAROverrideMagicMatches(u8 type, const u8 *header) {
    if (header == nullptr)
        return false;
    if (type == BRSAROVERRIDE_BRWSD) {
        return memcmp(header, "RWSD", 4) == 0;
    }
    if (type == BRSAROVERRIDE_BRBNK) {
        return memcmp(header, "RBNK", 4) == 0;
    }
    if (type == BRSAROVERRIDE_BRSEQ) {
        return memcmp(header, "RSEQ", 4) == 0;
    }
    return false;
}

static bool FindEmbeddedRWAROffset(DVD::FileInfo &info, const BRSAROverrideSlot &entry, u32 searchStart, u32 &outOffset, u32 &outSize) {
    outOffset = 0;
    outSize = 0;
    if (searchStart >= entry.size)
        return false;

    u8 exactHeader[0x20] __attribute__((aligned(32)));
    if (searchStart + sizeof(exactHeader) <= entry.size && ReadOpenedDVDFileRange(info, exactHeader, sizeof(exactHeader), entry.dataOffset + searchStart) && memcmp(exactHeader, "RWAR", 4) == 0) {
        const u32 exactSize = ReadBE32(exactHeader + 8);
        if (exactSize >= 0x20 && searchStart + exactSize <= entry.size) {
            outOffset = searchStart;
            outSize = exactSize;
            return true;
        }
    }

    enum {
        kChunkSize = 0x800
    };
    u8 chunk[kChunkSize] __attribute__((aligned(32)));
    u32 offset = nw4r::ut::RoundUp(searchStart + 0x20, 0x20);
    while (offset + 0x20 <= entry.size) {
        u32 remaining = entry.size - offset;
        u32 readSize = remaining >= kChunkSize ? kChunkSize : remaining;
        readSize &= ~0x1F;
        if (readSize < 0x20)
            break;

        if (!ReadOpenedDVDFileRange(info, chunk, readSize, entry.dataOffset + offset)) {
            offset += readSize;
            continue;
        }

        for (u32 chunkOffset = 0; chunkOffset + 0x20 <= readSize; chunkOffset += 0x20) {
            if (memcmp(chunk + chunkOffset, "RWAR", 4) != 0)
                continue;

            const u32 candidateSize = ReadBE32(chunk + chunkOffset + 8);
            const u32 candidateOffset = offset + chunkOffset;
            if (candidateSize >= 0x20 && candidateOffset + candidateSize <= entry.size) {
                outOffset = candidateOffset;
                outSize = candidateSize;
                return true;
            }
        }

        offset += readSize;
    }

    return false;
}

static bool FindEmbeddedRWAROffsetInMemory(const u8 *data, u32 dataSize, u32 searchStart, u32 &outOffset, u32 &outSize) {
    outOffset = 0;
    outSize = 0;
    if (data == nullptr || searchStart >= dataSize)
        return false;

    if (searchStart + 0x20 <= dataSize && memcmp(data + searchStart, "RWAR", 4) == 0) {
        const u32 exactSize = ReadBE32(data + searchStart + 8);
        if (exactSize >= 0x20 && searchStart + exactSize <= dataSize) {
            outOffset = searchStart;
            outSize = exactSize;
            return true;
        }
    }

    u32 offset = nw4r::ut::RoundUp(searchStart + 0x20, 0x20);
    while (offset + 0x20 <= dataSize) {
        if (memcmp(data + offset, "RWAR", 4) == 0) {
            const u32 candidateSize = ReadBE32(data + offset + 8);
            if (candidateSize >= 0x20 && offset + candidateSize <= dataSize) {
                outOffset = offset;
                outSize = candidateSize;
                return true;
            }
        }
        offset += 0x20;
    }

    return false;
}

static bool TryGetCompressedBRSAROverrideLayout(BRSAROverrideSlot &entry, BRSAROverrideLayout &outLayout) {
    EGG::Heap *heap = (System::sInstance != nullptr ? static_cast<EGG::Heap *>(System::sInstance->heap) : static_cast<EGG::Heap *>(nullptr));
    if (heap == nullptr)
        heap = RKSystem::mInstance.EGGRootMEM2;
    if (heap == nullptr)
        return false;

    u8 *entryData = EGG::Heap::alloc<u8>(entry.size, 0x20, heap);
    if (entryData == nullptr)
        return false;

    const bool readOk = ReadOverrideDataRange(entry.sourcePathOffset, entry.sourceEntryNum, entry.flags, entry.dataOffset, entryData, entry.size, 0);
    if (!readOk || !BRSAROverrideMagicMatches(entry.type, entryData)) {
        EGG::Heap::free(entryData, heap);

        return false;
    }

    const u32 fileSize = ReadBE32(entryData + 8);
    if (fileSize < 0x20 || fileSize > entry.size) {
        EGG::Heap::free(entryData, heap);
        entry.layoutState = 2;

        return false;
    }

    outLayout.fileSize = fileSize;

    const u32 searchStart = nw4r::ut::RoundUp(fileSize, 0x20);
    u32 waveOffset = 0;
    u32 waveSize = 0;
    if (FindEmbeddedRWAROffsetInMemory(entryData, entry.size, searchStart, waveOffset, waveSize)) {
        outLayout.waveOffset = waveOffset;
        outLayout.waveSize = waveSize;
    }

    EGG::Heap::free(entryData, heap);
    entry.fileDataSize = outLayout.fileSize;
    entry.waveDataOffset = outLayout.waveOffset;
    entry.waveDataSize = outLayout.waveSize;
    entry.layoutState = 1;
    return true;
}

static bool TryGetBRSAROverrideLayout(BRSAROverrideSlot &entry, BRSAROverrideLayout &outLayout) {
    outLayout.fileSize = 0;
    outLayout.waveOffset = 0;
    outLayout.waveSize = 0;

    if (entry.layoutState == 1) {
        outLayout.fileSize = entry.fileDataSize;
        outLayout.waveOffset = entry.waveDataOffset;
        outLayout.waveSize = entry.waveDataSize;
        return true;
    }
    if (entry.layoutState == 2)
        return false;

    const char *relativePath = (sActiveOverrideDatabase != nullptr ? GetPooledString(*sActiveOverrideDatabase, entry.sourcePathOffset) : static_cast<const char *>(nullptr));
    if ((entry.flags & OVERRIDEENTRYFLAG_SOURCE_YAZ0) != 0) {
        return TryGetCompressedBRSAROverrideLayout(entry, outLayout);
    }

    char fullPath[OVERRIDE_MAX_PATH];
    if (relativePath == nullptr
      || !BuildOverridePathWithRoot(
        kModsRoot, sActiveOverrideDatabase != nullptr ? GetPooledString(*sActiveOverrideDatabase, entry.sourcePathOffset) : static_cast<const char *>(nullptr), nullptr, fullPath, sizeof(fullPath))
      || entry.size < 0x20) {
        return false;
    }

    DVD::FileInfo info;
    if (!(entry.sourceEntryNum >= 0 ? DVD::FastOpen(entry.sourceEntryNum, &info) : DVD::Open(fullPath, &info))) {
        return false;
    }

    u8 header[0x20] __attribute__((aligned(32)));
    const bool headerReadOk = ReadOpenedDVDFileRange(info, header, sizeof(header), entry.dataOffset);
    if (!headerReadOk) {
        DVD::Close(&info);

        return false;
    }
    if (!BRSAROverrideMagicMatches(entry.type, header)) {
        DVD::Close(&info);

        return false;
    }

    const u32 fileSize = ReadBE32(header + 8);
    if (fileSize < 0x20 || fileSize > entry.size) {
        DVD::Close(&info);
        entry.layoutState = 2;

        return false;
    }

    outLayout.fileSize = fileSize;

    const u32 searchStart = nw4r::ut::RoundUp(fileSize, 0x20);
    u32 waveOffset = 0;
    u32 waveSize = 0;
    if (FindEmbeddedRWAROffset(info, entry, searchStart, waveOffset, waveSize)) {
        outLayout.waveOffset = waveOffset;
        outLayout.waveSize = waveSize;
    }

    DVD::Close(&info);

    entry.fileDataSize = outLayout.fileSize;
    entry.waveDataOffset = outLayout.waveOffset;
    entry.waveDataSize = outLayout.waveSize;
    entry.layoutState = 1;
    return true;
}

static u32 GetOverrideDatabaseFootprint(u32 taggedCount, u32 wholeFileCount, u32 brsarCount, u32 tagCapacity, u32 stringBytes) {
    u32 size = 0;
    size += nw4r::ut::RoundUp(sizeof(TaggedOverrideEntry) * taggedCount, 0x20);
    size += nw4r::ut::RoundUp(sizeof(WholeFileOverrideEntry) * wholeFileCount, 0x20);
    if (brsarCount > 0) {
        size += nw4r::ut::RoundUp(sizeof(BRSAROverrideSlot) * kBRSAROverrideSlotCount, 0x20);
    }
    size += nw4r::ut::RoundUp(sizeof(OverrideTagEntry) * tagCapacity, 0x20);
    size += nw4r::ut::RoundUp(stringBytes, 0x20);
    return size;
}

static void InitializeOverrideDatabaseViews(
  OverrideDatabase &database, void *block, u32 blockSize, EGG::Heap *heap, u32 taggedCount, u32 wholeFileCount, u32 brsarCount, u32 tagCapacity, u32 stringBytes) {
    database.block = block;
    database.blockSize = blockSize;
    database.heap = heap;
    database.stringPool = nullptr;
    database.stringPoolSize = stringBytes;
    database.stringPoolUsed = 0;
    database.tags = nullptr;
    database.tagCount = 0;
    database.tagCapacity = tagCapacity;
    database.taggedEntries = nullptr;
    database.taggedCount = taggedCount;
    database.wholeFileEntries = nullptr;
    database.wholeFileCount = wholeFileCount;
    database.brsarSlots = nullptr;
    database.brsarSlotCount = 0;
    database.brsarCount = brsarCount;

    char *cursor = static_cast<char *>(block);
    if (taggedCount > 0) {
        database.taggedEntries = reinterpret_cast<TaggedOverrideEntry *>(cursor);
        cursor += nw4r::ut::RoundUp(sizeof(TaggedOverrideEntry) * taggedCount, 0x20);
    }
    if (wholeFileCount > 0) {
        database.wholeFileEntries = reinterpret_cast<WholeFileOverrideEntry *>(cursor);
        cursor += nw4r::ut::RoundUp(sizeof(WholeFileOverrideEntry) * wholeFileCount, 0x20);
    }
    if (brsarCount > 0) {
        database.brsarSlots = reinterpret_cast<BRSAROverrideSlot *>(cursor);
        database.brsarSlotCount = kBRSAROverrideSlotCount;
        cursor += nw4r::ut::RoundUp(sizeof(BRSAROverrideSlot) * kBRSAROverrideSlotCount, 0x20);
    }
    if (tagCapacity > 0) {
        database.tags = reinterpret_cast<OverrideTagEntry *>(cursor);
        cursor += nw4r::ut::RoundUp(sizeof(OverrideTagEntry) * tagCapacity, 0x20);
    }
    if (stringBytes > 0) {
        database.stringPool = cursor;
    }

    if (database.brsarSlots != nullptr) {
        memset(database.brsarSlots, 0, sizeof(BRSAROverrideSlot) * database.brsarSlotCount);
        for (u32 i = 0; i < database.brsarSlotCount; ++i) {
            database.brsarSlots[i].sourcePathOffset = kInvalidPoolOffset;
            database.brsarSlots[i].sourceEntryNum = kInvalidDVDEntryNum;
        }
    }
}

static void CompactOverrideDatabase(OverrideDatabase &database, u32 taggedCapacity, u32 wholeFileCapacity, u32 brsarCapacity) {
    if (database.block == nullptr || database.heap == nullptr || database.stringPool == nullptr)
        return;

    const u32 compactSize = GetOverrideDatabaseFootprint(taggedCapacity, wholeFileCapacity, brsarCapacity, database.tagCount, database.stringPoolUsed);
    const u32 compactPoolOffset = GetOverrideDatabaseFootprint(taggedCapacity, wholeFileCapacity, brsarCapacity, database.tagCount, 0);
    char *compactStringPool = static_cast<char *>(database.block) + compactPoolOffset;
    if (database.stringPoolUsed > 0 && compactStringPool != database.stringPool) {
        memmove(compactStringPool, database.stringPool, database.stringPoolUsed);
    }

    database.stringPool = compactStringPool;
    database.stringPoolSize = database.stringPoolUsed;
    database.tagCapacity = database.tagCount;

    const u32 resizedSize = database.heap->resizeForMBlock(database.block, compactSize);
    if (resizedSize != 0)
        database.blockSize = resizedSize;
}

static void EnsureOverrideIndicesBuilt() {
    if (sOverrideIndicesAttempted)
        return;

    if (!ModsRootExists()) {
        FreeOverrideDatabase(sOverrideDatabase);
        sOverrideIndicesAttempted = true;
        return;
    }

    sOverrideIndicesAttempted = true;

    // Count first, then allocate tightly and fill the persistent index.
    u8 brsarSlotOccupied[kBRSAROverrideSlotCount];
    memset(brsarSlotOccupied, 0, sizeof(brsarSlotOccupied));
    ScanBuildState countState = {nullptr, nullptr, 0, false, nullptr, 0, false, nullptr, 0, false, 0, 0, brsarSlotOccupied};
    ScanModsDir(countState, kMaxOverridesTotal, kMaxOverridesTotal, kMaxOverridesTotal);

    if (countState.taggedCount >= kMaxOverridesTotal) {
        countState.taggedTruncated = true;
    }
    if (countState.wholeFileCount >= kMaxOverridesTotal) {
        countState.wholeFileTruncated = true;
    }
    if (countState.brsarCount >= kMaxOverridesTotal) {
        countState.brsarTruncated = true;
    }

    if (countState.taggedCount == 0 && countState.wholeFileCount == 0 && countState.brsarCount == 0) {
        FreeOverrideDatabase(sOverrideDatabase);
        return;
    }

    const u32 tagCapacity = countState.taggedCount;
    const u32 requiredSize = GetOverrideDatabaseFootprint(countState.taggedCount, countState.wholeFileCount, countState.brsarCount, tagCapacity, countState.stringBytes + countState.tagStringBytes);

    EGG::Heap *databaseHeap = GetPersistentOverrideHeap(requiredSize);
    if (databaseHeap == nullptr) {
        FreeOverrideDatabase(sOverrideDatabase);
        return;
    }

    void *databaseBlock = EGG::Heap::alloc(requiredSize, 0x20, databaseHeap);
    if (databaseBlock == nullptr) {
        FreeOverrideDatabase(sOverrideDatabase);
        return;
    }

    OverrideDatabase database = {};
    InitializeOverrideDatabaseViews(
      database, databaseBlock, requiredSize, databaseHeap, countState.taggedCount, countState.wholeFileCount, countState.brsarCount, tagCapacity, countState.stringBytes + countState.tagStringBytes);

    sActiveOverrideDatabase = &database;
    ScanBuildState fillState = {&database, database.taggedEntries, 0, false, database.wholeFileEntries, 0, false, database.brsarSlots, 0, false, 0, 0, nullptr};
    ScanModsDir(fillState, database.taggedCount, database.wholeFileCount, database.brsarCount);
    database.taggedCount = fillState.taggedCount;
    database.wholeFileCount = fillState.wholeFileCount;
    database.brsarCount = fillState.brsarCount;

    if (database.taggedEntries != nullptr && database.taggedCount >= 2)
        qsort(database.taggedEntries, database.taggedCount, sizeof(TaggedOverrideEntry), CompareTaggedOverrideEntries);
    BuildTaggedOverrideRanges(database);
    if (database.wholeFileEntries != nullptr && database.wholeFileCount >= 2)
        qsort(database.wholeFileEntries, database.wholeFileCount, sizeof(WholeFileOverrideEntry), CompareWholeFileEntries);
    CompactOverrideDatabase(database, countState.taggedCount, countState.wholeFileCount, countState.brsarCount);

    FreeOverrideDatabase(sOverrideDatabase);
    sOverrideDatabase = database;
    sActiveOverrideDatabase = &sOverrideDatabase;
}

static bool ResolveLooseBRSAROverride(u32 fileId, BRSAROverrideSlot *&outEntry, BRSAROverrideLayout &outLayout) {
    outEntry = nullptr;
    outLayout.fileSize = 0;
    outLayout.waveOffset = 0;
    outLayout.waveSize = 0;

    RefreshOverrideCacheState();
    if (!(Settings::Mgr::IsCreated() && Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_LOOSEARCHIVEOVERRIDES) == LOOSEARCHIVEOVERRIDES_ENABLED))
        return false;

    EnsureOverrideIndicesBuilt();
    outEntry = FindBRSAROverrideSlot(fileId);
    if (outEntry == nullptr)
        return false;
    return TryGetBRSAROverrideLayout(*outEntry, outLayout);
}

static BOOL DVDOpenWithLooseOverride(const char *path, DVD::FileInfo *info) {
    if (path == nullptr || info == nullptr)
        return false;

    const s32 entryNum = ConvertPathToEntryNumWithLooseOverride(path);
    if (entryNum < 0)
        return false;

    return DVD::FastOpen(entryNum, info);
}
kmBranch(0x8015e2bc, DVDOpenWithLooseOverride);

static u32 GetFileDataStart(const ARC::Header *header) {
    if (header == nullptr)
        return 0;
    const u32 metaEnd = header->nodeOffset + header->combinedNodeSize;
    u32 dataStart = header->fileOffset;
    if (dataStart < metaEnd)
        dataStart = metaEnd;
    return nw4r::ut::RoundUp(dataStart, 0x20);
}

static bool BuildStructuralAddedFiles(const PendingStructuralAddCandidate *candidates, u32 candidateCount, PendingStructuralAdd *&outAddedFiles, u32 &outAddedFileCount, char *&outPathPool,
  u32 &outPathPoolSize, u32 &outAddedNameBytes, u32 oldStringTableSize, EGG::Heap *heap) {
    outAddedFiles = nullptr;
    outAddedFileCount = 0;
    outPathPool = nullptr;
    outPathPoolSize = 0;
    outAddedNameBytes = 0;
    if (candidateCount == 0)
        return true;
    if (heap == nullptr)
        return false;

    u32 uniqueCount = 0;
    u32 pathBytes = 0;
    u32 nameBytes = 0;
    char previousPath[OVERRIDE_MAX_PATH];
    previousPath[0] = '\0';
    u16 previousParent = kInvalidScratchIndex16;
    bool hasPrevious = false;

    for (u32 i = 0; i < candidateCount; ++i) {
        const PendingStructuralAddCandidate &candidate = candidates[i];
        char matchName[OVERRIDE_MAX_PATH];
        if (!GetTaggedEntryMatchName(sOverrideDatabase.taggedEntries[candidate.overrideIndex], matchName, sizeof(matchName)) || matchName[0] == '\0') {
            continue;
        }

        const char *basename = FindBasename(matchName);
        if (basename == nullptr || basename[0] == '\0')
            continue;

        if (hasPrevious && previousParent == candidate.parentDirIndex && strcmp(previousPath, matchName) == 0) {
            continue;
        }

        pathBytes += static_cast<u32>(strlen(matchName)) + 1;
        nameBytes += static_cast<u32>(strlen(basename)) + 1;
        snprintf(previousPath, sizeof(previousPath), "%s", matchName);
        previousParent = candidate.parentDirIndex;
        hasPrevious = true;
        ++uniqueCount;
    }

    if (uniqueCount == 0)
        return true;

    PendingStructuralAdd *addedFiles = EGG::Heap::alloc<PendingStructuralAdd>(sizeof(PendingStructuralAdd) * uniqueCount, 0x20, heap);
    char *pathPool = EGG::Heap::alloc<char>(pathBytes, 0x20, heap);
    if (addedFiles == nullptr || pathPool == nullptr) {
        if (addedFiles != nullptr)
            EGG::Heap::free(addedFiles, heap);
        if (pathPool != nullptr)
            EGG::Heap::free(pathPool, heap);
        return false;
    }

    uniqueCount = 0;
    pathBytes = 0;
    nameBytes = 0;
    previousPath[0] = '\0';
    previousParent = kInvalidScratchIndex16;
    hasPrevious = false;

    for (u32 i = 0; i < candidateCount; ++i) {
        const PendingStructuralAddCandidate &candidate = candidates[i];
        char matchName[OVERRIDE_MAX_PATH];
        if (!GetTaggedEntryMatchName(sOverrideDatabase.taggedEntries[candidate.overrideIndex], matchName, sizeof(matchName)) || matchName[0] == '\0') {
            continue;
        }

        const char *basename = FindBasename(matchName);
        if (basename == nullptr || basename[0] == '\0')
            continue;

        if (hasPrevious && previousParent == candidate.parentDirIndex && strcmp(previousPath, matchName) == 0) {
            addedFiles[uniqueCount - 1].overrideIndex = candidate.overrideIndex;
            continue;
        }

        const u32 fullLen = static_cast<u32>(strlen(matchName)) + 1;
        const u32 nameLen = static_cast<u32>(strlen(basename)) + 1;
        memcpy(pathPool + pathBytes, matchName, fullLen);

        addedFiles[uniqueCount].parentDirIndex = candidate.parentDirIndex;
        addedFiles[uniqueCount].overrideIndex = candidate.overrideIndex;
        addedFiles[uniqueCount].pathOffset = pathBytes;
        addedFiles[uniqueCount].nameOffset = oldStringTableSize + nameBytes;

        pathBytes += fullLen;
        nameBytes += nameLen;
        snprintf(previousPath, sizeof(previousPath), "%s", matchName);
        previousParent = candidate.parentDirIndex;
        hasPrevious = true;
        ++uniqueCount;
    }

    outAddedFiles = addedFiles;
    outAddedFileCount = uniqueCount;
    outPathPool = pathPool;
    outPathPoolSize = pathBytes;
    outAddedNameBytes = nameBytes;
    return true;
}

struct StructuralRebuildContext {
    const U8Node *oldNodes;
    u32 oldNodeCount;
    const char *oldStringTable;
    const u16 *nodeOverrideIndex;
    const u8 *nodeDeleteFlags;
    const PendingStructuralAdd *addedFiles;
    u32 addedFileCount;
    const char *addedPathPool;
    u8 *addedFileEmitted;
    const u8 *dirKeepFlags;
    EGG::Heap *tempHeap;
    u32 childScratchCapacity;
    u8 *oldArchiveBase;
    u8 *newBuffer;
    U8Node *newNodes;
    char *newStringTable;
    u32 newStringTableSize;
    u32 nextStringOffset;
    u32 writeOffset;
    u32 nextNodeIndex;
    u32 patchedNodes;
    u32 rangeStart;
    u32 *entryAppliedBits;
};

static bool AppendStructuralString(StructuralRebuildContext &context, const char *name, u32 &outOffset) {
    if (name == nullptr)
        name = "";
    const u32 nameBytes = strlen(name) + 1;
    if (context.newStringTable == nullptr || context.nextStringOffset + nameBytes > context.newStringTableSize) {
        return false;
    }

    outOffset = context.nextStringOffset;
    memcpy(context.newStringTable + outOffset, name, nameBytes);
    context.nextStringOffset += nameBytes;
    return true;
}

static void ZeroStructuralFilePadding(u8 *buffer, u32 offset, u32 size) {
    if (buffer == nullptr)
        return;
    const u32 paddedSize = nw4r::ut::RoundUp(size, 0x20);
    if (paddedSize > size) {
        memset(buffer + offset + size, 0, paddedSize - size);
    }
}

static bool EmitStructuralExistingFileNode(u32 oldNodeIdx, StructuralRebuildContext &context) {
    const U8Node &oldNode = context.oldNodes[oldNodeIdx];
    const u16 idx = context.nodeOverrideIndex[oldNodeIdx];

    const u32 newNodeIdx = context.nextNodeIndex++;
    U8Node &newNode = context.newNodes[newNodeIdx];
    u32 nameOffset = 0;
    if (!AppendStructuralString(context, context.oldStringTable + (oldNode.typeName & 0x00FFFFFF), nameOffset)) {
        return false;
    }
    newNode.typeName = nameOffset;

    const u32 writeOffset = nw4r::ut::RoundUp(context.writeOffset, 0x20);
    newNode.dataOffset = writeOffset;
    newNode.dataSize = (idx != kInvalidScratchIndex16) ? sOverrideDatabase.taggedEntries[idx].size : oldNode.dataSize;

    if (idx != kInvalidScratchIndex16) {
        const TaggedOverrideEntry &entry = sOverrideDatabase.taggedEntries[idx];
        if (!ReadOverrideDataRange(entry.sourcePathOffset, entry.sourceEntryNum, entry.flags, entry.dataOffset, context.newBuffer + writeOffset, entry.size, 0)) {
            return false;
        }
        if (context.entryAppliedBits != nullptr) {
            context.entryAppliedBits[(idx - context.rangeStart) >> 5] |= (1u << ((idx - context.rangeStart) & 31));
        }
        ++context.patchedNodes;
    } else {
        memcpy(context.newBuffer + writeOffset, context.oldArchiveBase + oldNode.dataOffset, oldNode.dataSize);
    }

    const u32 paddedSize = nw4r::ut::RoundUp(newNode.dataSize, 0x20);
    ZeroStructuralFilePadding(context.newBuffer, writeOffset, newNode.dataSize);
    context.writeOffset = writeOffset + paddedSize;
    return true;
}

static bool EmitStructuralAddedFileNode(u32 addedIndex, StructuralRebuildContext &context) {
    const PendingStructuralAdd &added = context.addedFiles[addedIndex];
    const TaggedOverrideEntry &entry = sOverrideDatabase.taggedEntries[added.overrideIndex];

    const u32 newNodeIdx = context.nextNodeIndex++;
    U8Node &newNode = context.newNodes[newNodeIdx];
    u32 nameOffset = 0;
    if (!AppendStructuralString(context,
          FindBasename(context.addedFiles != nullptr && context.addedPathPool != nullptr && addedIndex < context.addedFileCount ? context.addedPathPool + context.addedFiles[addedIndex].pathOffset
                                                                                                                                : static_cast<const char *>(nullptr)),
          nameOffset)) {
        return false;
    }
    newNode.typeName = nameOffset;

    const u32 writeOffset = nw4r::ut::RoundUp(context.writeOffset, 0x20);
    newNode.dataOffset = writeOffset;
    newNode.dataSize = entry.size;

    if (!ReadOverrideDataRange(entry.sourcePathOffset, entry.sourceEntryNum, entry.flags, entry.dataOffset, context.newBuffer + writeOffset, entry.size, 0)) {
        return false;
    }

    const u32 paddedSize = nw4r::ut::RoundUp(newNode.dataSize, 0x20);
    ZeroStructuralFilePadding(context.newBuffer, writeOffset, newNode.dataSize);
    context.writeOffset = writeOffset + paddedSize;

    if (context.entryAppliedBits != nullptr) {
        context.entryAppliedBits[(added.overrideIndex - context.rangeStart) >> 5] |= (1u << ((added.overrideIndex - context.rangeStart) & 31));
    }
    ++context.patchedNodes;
    return true;
}

static bool StructuralDirectoryHasDirectAdditions(u32 oldDirIdx, const PendingStructuralAdd *addedFiles, u32 addedFileCount) {
    for (u32 addedIdx = 0; addedIdx < addedFileCount; ++addedIdx) {
        if (addedFiles[addedIdx].parentDirIndex == oldDirIdx)
            return true;
    }
    return false;
}

static bool MarkStructuralKeptDirectories(u32 oldDirIdx, const U8Node *nodes, const u8 *nodeDeleteFlags, const PendingStructuralAdd *addedFiles, u32 addedFileCount, u8 *dirKeepFlags) {
    bool hasContent = (oldDirIdx == 0) || StructuralDirectoryHasDirectAdditions(oldDirIdx, addedFiles, addedFileCount);

    u32 childIdx = oldDirIdx + 1;
    const u32 dirEnd = nodes[oldDirIdx].dataSize;
    while (childIdx < dirEnd) {
        const U8Node &child = nodes[childIdx];
        if (((child.typeName >> 24) != 0)) {
            if (MarkStructuralKeptDirectories(childIdx, nodes, nodeDeleteFlags, addedFiles, addedFileCount, dirKeepFlags)) {
                hasContent = true;
            }
            childIdx = child.dataSize;
            continue;
        }

        if (nodeDeleteFlags[childIdx] == 0) {
            hasContent = true;
        }
        ++childIdx;
    }

    dirKeepFlags[oldDirIdx] = hasContent ? 1 : 0;
    return hasContent;
}

static void MarkDeletedOverridesInSubtree(u32 oldDirIdx, StructuralRebuildContext &context) {
    const u32 dirEnd = context.oldNodes[oldDirIdx].dataSize;
    for (u32 nodeIdx = oldDirIdx + 1; nodeIdx < dirEnd; ++nodeIdx) {
        if (((context.oldNodes[nodeIdx].typeName >> 24) != 0))
            continue;
        if (context.nodeDeleteFlags[nodeIdx] == 0)
            continue;

        const u16 deleteIdx = context.nodeOverrideIndex[nodeIdx];
        if (deleteIdx == kInvalidScratchIndex16)
            continue;

        if (context.entryAppliedBits != nullptr) {
            context.entryAppliedBits[(deleteIdx - context.rangeStart) >> 5] |= (1u << ((deleteIdx - context.rangeStart) & 31));
        }
        ++context.patchedNodes;
    }
}

static bool EmitStructuralDirectoryChildren(u32 oldDirIdx, u32 parentNewIdx, StructuralRebuildContext &context) {
    if (context.tempHeap == nullptr || context.childScratchCapacity == 0)
        return false;

    StructuralChildRef *children = EGG::Heap::alloc<StructuralChildRef>(sizeof(StructuralChildRef) * context.childScratchCapacity, 0x20, context.tempHeap);
    if (children == nullptr)
        return false;

    u32 childCount = 0;
    u32 childIdx = oldDirIdx + 1;
    const u32 dirEnd = context.oldNodes[oldDirIdx].dataSize;
    while (childIdx < dirEnd) {
        const U8Node &child = context.oldNodes[childIdx];
        const char *childName = context.oldStringTable + (child.typeName & 0x00FFFFFF);
        if (((child.typeName >> 24) != 0)) {
            if (context.dirKeepFlags != nullptr && context.dirKeepFlags[childIdx] == 0) {
                MarkDeletedOverridesInSubtree(childIdx, context);
                childIdx = child.dataSize;
                continue;
            }

            if (childCount >= context.childScratchCapacity) {
                EGG::Heap::free(children, context.tempHeap);
                return false;
            }
            children[childCount].oldNodeIndex = childIdx;
            children[childCount].addedFileIndex = 0;
            children[childCount].name = childName;
            children[childCount].isAddedFile = false;
            ++childCount;
            childIdx = child.dataSize;
            continue;
        }

        if (context.nodeDeleteFlags[childIdx] != 0) {
            const u16 deleteIdx = context.nodeOverrideIndex[childIdx];
            if (deleteIdx != kInvalidScratchIndex16) {
                if (context.entryAppliedBits != nullptr) {
                    context.entryAppliedBits[(deleteIdx - context.rangeStart) >> 5] |= (1u << ((deleteIdx - context.rangeStart) & 31));
                }
                ++context.patchedNodes;
            }
        } else {
            if (childCount >= context.childScratchCapacity) {
                EGG::Heap::free(children, context.tempHeap);
                return false;
            }
            children[childCount].oldNodeIndex = childIdx;
            children[childCount].addedFileIndex = 0;
            children[childCount].name = childName;
            children[childCount].isAddedFile = false;
            ++childCount;
        }
        ++childIdx;
    }

    for (u32 addedIdx = 0; addedIdx < context.addedFileCount; ++addedIdx) {
        if (context.addedFileEmitted != nullptr && context.addedFileEmitted[addedIdx] != 0)
            continue;
        if (context.addedFiles[addedIdx].parentDirIndex != oldDirIdx)
            continue;

        const char *addedName =
          FindBasename(context.addedFiles != nullptr && context.addedPathPool != nullptr && addedIdx < context.addedFileCount ? context.addedPathPool + context.addedFiles[addedIdx].pathOffset
                                                                                                                              : static_cast<const char *>(nullptr));
        if (addedName == nullptr || addedName[0] == '\0')
            continue;
        if (childCount >= context.childScratchCapacity) {
            EGG::Heap::free(children, context.tempHeap);
            return false;
        }

        children[childCount].oldNodeIndex = 0;
        children[childCount].addedFileIndex = addedIdx;
        children[childCount].name = addedName;
        children[childCount].isAddedFile = true;
        ++childCount;
    }

    bool success = true;
    for (u32 sortedIdx = 0; sortedIdx < childCount; ++sortedIdx) {
        const StructuralChildRef childRef = children[sortedIdx];
        if (childRef.isAddedFile) {
            if (context.addedFileEmitted != nullptr)
                context.addedFileEmitted[childRef.addedFileIndex] = 1;
            if (!EmitStructuralAddedFileNode(childRef.addedFileIndex, context)) {
                success = false;
                break;
            }
            continue;
        }

        const U8Node &child = context.oldNodes[childRef.oldNodeIndex];
        if (((child.typeName >> 24) != 0)) {
            const u32 newDirIdx = context.nextNodeIndex++;
            U8Node &newDir = context.newNodes[newDirIdx];
            u32 nameOffset = 0;
            if (!AppendStructuralString(context, context.oldStringTable + (context.oldNodes[childRef.oldNodeIndex].typeName & 0x00FFFFFF), nameOffset)) {
                success = false;
                break;
            }
            newDir.typeName = 0x01000000u | nameOffset;
            newDir.dataOffset = parentNewIdx;
            newDir.dataSize = newDirIdx + 1;
            if (!EmitStructuralDirectoryChildren(childRef.oldNodeIndex, newDirIdx, context)) {
                success = false;
                break;
            }
            newDir.dataSize = context.nextNodeIndex;
        } else if (!EmitStructuralExistingFileNode(childRef.oldNodeIndex, context)) {
            success = false;
            break;
        }
    }

    EGG::Heap::free(children, context.tempHeap);
    return success;
}

static bool EmitStructuralRootNode(u32 oldRootIdx, StructuralRebuildContext &context) {
    const u32 newRootIdx = context.nextNodeIndex++;
    U8Node &newRoot = context.newNodes[newRootIdx];
    u32 rootNameOffset = 0;
    if (!AppendStructuralString(context, context.oldStringTable + (context.oldNodes[oldRootIdx].typeName & 0x00FFFFFF), rootNameOffset)) {
        return false;
    }
    newRoot.typeName = 0x01000000u | rootNameOffset;
    newRoot.dataOffset = context.oldNodes[oldRootIdx].dataOffset;
    newRoot.dataSize = newRootIdx + 1;

    if (!EmitStructuralDirectoryChildren(oldRootIdx, newRootIdx, context)) {
        return false;
    }

    newRoot.dataSize = context.nextNodeIndex;
    return true;
}

static u32 CountStructuralKeptOldNameBytes(u32 oldDirIdx, const U8Node *nodes, const char *stringTable, const u8 *nodeDeleteFlags, const u8 *dirKeepFlags) {
    if (nodes == nullptr || stringTable == nullptr)
        return 0;

    u32 total = 0;
    u32 childIdx = oldDirIdx + 1;
    const u32 dirEnd = nodes[oldDirIdx].dataSize;
    while (childIdx < dirEnd) {
        const U8Node &child = nodes[childIdx];
        if (((child.typeName >> 24) != 0)) {
            if (dirKeepFlags == nullptr || dirKeepFlags[childIdx] != 0) {
                const char *name = stringTable + (child.typeName & 0x00FFFFFF);
                total += strlen(name) + 1;
                total += CountStructuralKeptOldNameBytes(childIdx, nodes, stringTable, nodeDeleteFlags, dirKeepFlags);
            }
            childIdx = child.dataSize;
            continue;
        }

        if (nodeDeleteFlags == nullptr || nodeDeleteFlags[childIdx] == 0) {
            const char *name = stringTable + (child.typeName & 0x00FFFFFF);
            total += strlen(name) + 1;
        }
        ++childIdx;
    }
    return total;
}

static void FreeStructuralRebuildTemps(PendingStructuralAdd *addedFiles, char *addedPathPool, u8 *addedFileEmitted, u8 *dirKeepFlags, EGG::Heap *heap) {
    if (addedFiles != nullptr)
        EGG::Heap::free(addedFiles, heap);
    if (addedPathPool != nullptr)
        EGG::Heap::free(addedPathPool, heap);
    if (addedFileEmitted != nullptr)
        EGG::Heap::free(addedFileEmitted, heap);
    if (dirKeepFlags != nullptr)
        EGG::Heap::free(dirKeepFlags, heap);
}

static void FreeStructuralMatchTemps(u8 *nodeDeleteFlags, PendingStructuralAddCandidate *structuralAddCandidates, EGG::Heap *heap) {
    if (nodeDeleteFlags != nullptr)
        EGG::Heap::free(nodeDeleteFlags, heap);
    if (structuralAddCandidates != nullptr)
        EGG::Heap::free(structuralAddCandidates, heap);
}

static bool RebuildArchiveWithStructuralOverrides(const char *archiveBaseLower, u8 *&archiveBase, u32 &archiveSize, EGG::Heap *sourceHeap, EGG::Heap *&archiveHeap, ARC::Header *header,
  const U8Node *nodes, u32 nodeCount, const u16 *nodeOverrideIndex, const u8 *nodeDeleteFlags, const PendingStructuralAddCandidate *addCandidates, u32 addCandidateCount, u32 rangeStart,
  u32 taggedCandidates, u32 *entryAppliedBits, u32 missingOverrides, u32 *outAppliedOverrides, u32 *outPatchedNodes, u32 *outMissingOverrides) {
    PendingStructuralAdd *addedFiles = nullptr;
    char *addedPathPool = nullptr;
    u8 *addedFileEmitted = nullptr;
    u8 *dirKeepFlags = nullptr;
    u32 addedPathPoolSize = 0;
    u32 addedNameBytes = 0;
    bool success = false;

    const u32 estimatedTempBytes = (header != nullptr ? header->combinedNodeSize : 0) + sizeof(StructuralChildRef) * (nodeCount + addCandidateCount) + 0x10000;
    HeapCandidate tempCandidates[4];
    tempCandidates[0].heap = RKSystem::mInstance.EGGRootMEM2;
    tempCandidates[0].reclaimedBytes = 0;
    tempCandidates[1].heap = RKSystem::mInstance.EGGRootMEM1;
    tempCandidates[1].reclaimedBytes = 0;
    tempCandidates[2].heap = (System::sInstance != nullptr ? static_cast<EGG::Heap *>(System::sInstance->heap) : static_cast<EGG::Heap *>(nullptr));
    tempCandidates[2].reclaimedBytes = 0;
    tempCandidates[3].heap = sourceHeap;
    tempCandidates[3].reclaimedBytes = 0;
    EGG::Heap *tempHeap = FindHeapWithSpace(tempCandidates, 4, estimatedTempBytes);
    if (tempHeap == nullptr)
        tempHeap = tempCandidates[2].heap;
    if (tempHeap == nullptr)
        tempHeap = sourceHeap;
    if (tempHeap == nullptr) {
        return false;
    }

    const u32 oldNodeBytes = sizeof(U8Node) * nodeCount;
    if (header == nullptr || header->combinedNodeSize < oldNodeBytes) {
        return false;
    }
    const u32 nodeOffset = header->nodeOffset;
    const u32 oldCombinedNodeSize = header->combinedNodeSize;
    const u32 oldStringTableSize = oldCombinedNodeSize - oldNodeBytes;
    const char *oldStringTable = reinterpret_cast<const char *>(nodes + nodeCount);
    if (!BuildStructuralAddedFiles(addCandidates, addCandidateCount, addedFiles, addCandidateCount, addedPathPool, addedPathPoolSize, addedNameBytes, oldStringTableSize, tempHeap)) {
        return false;
    }
    if (addCandidateCount > 0) {
        addedFileEmitted = EGG::Heap::alloc<u8>(addCandidateCount, 0x20, tempHeap);
        if (addedFileEmitted == nullptr) {
            FreeStructuralRebuildTemps(addedFiles, addedPathPool, addedFileEmitted, dirKeepFlags, tempHeap);
            return false;
        }
        memset(addedFileEmitted, 0, addCandidateCount);
    }

    dirKeepFlags = EGG::Heap::alloc<u8>(nodeCount, 0x20, tempHeap);
    if (dirKeepFlags == nullptr) {
        FreeStructuralRebuildTemps(addedFiles, addedPathPool, addedFileEmitted, dirKeepFlags, tempHeap);
        return false;
    }
    memset(dirKeepFlags, 0, nodeCount);
    MarkStructuralKeptDirectories(0, nodes, nodeDeleteFlags, addedFiles, addCandidateCount, dirKeepFlags);

    u32 deletedFileCount = 0;
    u32 deletedDirCount = 0;
    u32 totalDataSize = 0;
    for (u32 nodeIdx = 1; nodeIdx < nodeCount; ++nodeIdx) {
        if (((nodes[nodeIdx].typeName >> 24) != 0)) {
            if (dirKeepFlags[nodeIdx] == 0)
                ++deletedDirCount;
            continue;
        }
        if (nodeDeleteFlags[nodeIdx] != 0) {
            ++deletedFileCount;
            continue;
        }

        u32 fileSize = nodes[nodeIdx].dataSize;
        const u16 idx = nodeOverrideIndex[nodeIdx];
        if (idx != kInvalidScratchIndex16) {
            fileSize = sOverrideDatabase.taggedEntries[idx].size;
        }
        totalDataSize += nw4r::ut::RoundUp(fileSize, 0x20);
    }
    for (u32 addedIdx = 0; addedIdx < addCandidateCount; ++addedIdx) {
        totalDataSize += nw4r::ut::RoundUp(sOverrideDatabase.taggedEntries[addedFiles[addedIdx].overrideIndex].size, 0x20);
    }

    const char *rootName = oldStringTable + (nodes[0].typeName & 0x00FFFFFF);
    const u32 newStringTableSize = strlen(rootName) + 1 + CountStructuralKeptOldNameBytes(0, nodes, oldStringTable, nodeDeleteFlags, dirKeepFlags) + addedNameBytes;
    const u32 newNodeCount = nodeCount - deletedFileCount - deletedDirCount + addCandidateCount;
    const u32 newCombinedNodeSize = sizeof(U8Node) * newNodeCount + newStringTableSize;
    const u32 newDataStart = nw4r::ut::RoundUp(nodeOffset + newCombinedNodeSize, 0x20);
    const u32 newSize = nw4r::ut::RoundUp(newDataStart + totalDataSize, 0x20);

    HeapCandidate candidates[4];
    candidates[0].heap = archiveHeap;
    candidates[0].reclaimedBytes = 0;
    candidates[1].heap = RKSystem::mInstance.EGGRootMEM2;
    candidates[1].reclaimedBytes = 0;
    candidates[2].heap = (System::sInstance != nullptr ? static_cast<EGG::Heap *>(System::sInstance->heap) : static_cast<EGG::Heap *>(nullptr));
    candidates[2].reclaimedBytes = 0;
    candidates[3].heap = RKSystem::mInstance.EGGRootMEM1;
    candidates[3].reclaimedBytes = 0;
    EGG::Heap *repackHeap = FindHeapWithSpace(candidates, 4, newSize);

    if (repackHeap == nullptr) {
        FreeStructuralRebuildTemps(addedFiles, addedPathPool, addedFileEmitted, dirKeepFlags, tempHeap);
        return false;
    }

    u8 *newBuffer = static_cast<u8 *>(EGG::Heap::alloc(newSize, 0x20, repackHeap));
    if (newBuffer == nullptr) {
        FreeStructuralRebuildTemps(addedFiles, addedPathPool, addedFileEmitted, dirKeepFlags, tempHeap);
        return false;
    }

    memcpy(newBuffer, archiveBase, nodeOffset);

    ARC::Header *newHeader = reinterpret_cast<ARC::Header *>(newBuffer);
    newHeader->combinedNodeSize = newCombinedNodeSize;
    newHeader->fileOffset = newDataStart;
    if (nodeOffset > 0x10) {
        memset(newBuffer + 0x10, 0xCC, nodeOffset - 0x10);
    }

    U8Node *newNodes = reinterpret_cast<U8Node *>(newBuffer + newHeader->nodeOffset);
    char *newStringTable = reinterpret_cast<char *>(newNodes + newNodeCount);
    memset(newStringTable, 0, newStringTableSize);
    const u32 fstEnd = nodeOffset + newCombinedNodeSize;
    if (newDataStart > fstEnd) {
        memset(newBuffer + fstEnd, 0, newDataStart - fstEnd);
    }

    StructuralRebuildContext context;
    context.oldNodes = nodes;
    context.oldNodeCount = nodeCount;
    context.oldStringTable = oldStringTable;
    context.nodeOverrideIndex = nodeOverrideIndex;
    context.nodeDeleteFlags = nodeDeleteFlags;
    context.addedFiles = addedFiles;
    context.addedFileCount = addCandidateCount;
    context.addedPathPool = addedPathPool;
    context.addedFileEmitted = addedFileEmitted;
    context.dirKeepFlags = dirKeepFlags;
    context.tempHeap = tempHeap;
    context.childScratchCapacity = nodeCount + addCandidateCount;
    context.oldArchiveBase = archiveBase;
    context.newBuffer = newBuffer;
    context.newNodes = newNodes;
    context.newStringTable = newStringTable;
    context.newStringTableSize = newStringTableSize;
    context.nextStringOffset = 0;
    context.writeOffset = newDataStart;
    context.nextNodeIndex = 0;
    context.patchedNodes = 0;
    context.rangeStart = rangeStart;
    context.entryAppliedBits = entryAppliedBits;

    success = EmitStructuralRootNode(0, context) && context.nextNodeIndex == newNodeCount && context.nextStringOffset == newStringTableSize;

    if (success) {
        const u32 finalSize = nw4r::ut::RoundUp(context.writeOffset, 0x20);
        if (finalSize < newSize) {
            memset(newBuffer + finalSize, 0, newSize - finalSize);
        }
        OS::DCStoreRange(newBuffer, finalSize);

        EGG::Heap::free(archiveBase, sourceHeap);
        archiveBase = newBuffer;
        archiveSize = finalSize;
        archiveHeap = repackHeap;

        const u32 appliedOverrides = CountAppliedEntries(entryAppliedBits, taggedCandidates);
        if (outAppliedOverrides != nullptr)
            *outAppliedOverrides = appliedOverrides;
        if (outPatchedNodes != nullptr)
            *outPatchedNodes = context.patchedNodes;
        if (outMissingOverrides != nullptr)
            *outMissingOverrides = missingOverrides;

    } else {
        EGG::Heap::free(newBuffer, repackHeap);
    }

    FreeStructuralRebuildTemps(addedFiles, addedPathPool, addedFileEmitted, dirKeepFlags, tempHeap);
    return success;
}

const char *ResolveWholeFileOverride(const char *path, char *resolvedPath, u32 resolvedSize, bool *outRedirected, s32 *outSourceEntryNum) {
    if (outRedirected != nullptr)
        *outRedirected = false;
    if (outSourceEntryNum != nullptr)
        *outSourceEntryNum = kInvalidDVDEntryNum;
    if (path == nullptr || resolvedPath == nullptr || resolvedSize == 0)
        return path;
    RefreshOverrideCacheState();
    if (!(Settings::Mgr::IsCreated() && Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_LOOSEARCHIVEOVERRIDES) == LOOSEARCHIVEOVERRIDES_ENABLED))
        return path;

    if (IsModsPath(path))
        return path;
    // Do not redirect individual loose-file requests for these raw resources into `/patches`.
    // Tagged archive-member overrides for the same extensions are also rejected during index construction.
    if ((EndsWithIgnoreCase(path, ".kcl") || EndsWithIgnoreCase(path, ".kmp") || EndsWithIgnoreCase(path, ".slt")))
        return path;
    EnsureOverrideIndicesBuilt();
    if (sOverrideDatabase.wholeFileEntries == nullptr || sOverrideDatabase.wholeFileCount == 0)
        return path;

    const char *base = FindBasename(path);
    if (base == nullptr || base[0] == '\0')
        return path;
    if (strlen(base) >= OVERRIDE_MAX_PATH)
        return path;

    char basenameLower[OVERRIDE_MAX_PATH];
    ToLowerCopy(basenameLower, base, sizeof(basenameLower));
    const WholeFileOverrideEntry *entry = FindWholeFileOverride(sOverrideDatabase, basenameLower);
    if (entry == nullptr)
        return path;
    if (!BuildOverridePathWithRoot(
          kModsRoot, sActiveOverrideDatabase != nullptr ? GetPooledString(*sActiveOverrideDatabase, entry->sourcePathOffset) : static_cast<const char *>(nullptr), nullptr, resolvedPath, resolvedSize))
        return path;
    if (outRedirected != nullptr)
        *outRedirected = true;
    if (outSourceEntryNum != nullptr)
        *outSourceEntryNum = entry->sourceEntryNum;
    return resolvedPath;
}

s32 ConvertPathToEntryNumWithLooseOverride(const char *path) {
    if (path == nullptr)
        return -1;

    char resolvedPath[OVERRIDE_MAX_PATH];
    s32 sourceEntryNum = kInvalidDVDEntryNum;
    const char *finalPath = ResolveWholeFileOverride(path, resolvedPath, sizeof(resolvedPath), nullptr, &sourceEntryNum);
    if (sourceEntryNum >= 0)
        return sourceEntryNum;
    return FSTIndex::ConvertPathToEntryNum(finalPath);
}
kmCall(0x800910b4, ConvertPathToEntryNumWithLooseOverride);
kmCall(0x8009130c, ConvertPathToEntryNumWithLooseOverride);
kmCall(0x80222500, ConvertPathToEntryNumWithLooseOverride);
kmCall(0x8052a914, ConvertPathToEntryNumWithLooseOverride);

bool IsModsPath(const char *path) {
    if (path == nullptr)
        return false;
    if (strcmp(path, kModsRoot) == 0)
        return true;
    if (strncmp(path, kModsRootPrefix, sizeof(kModsRootPrefix) - 1) == 0)
        return true;

    // Also treat the resolved SD root as internal to avoid recursive redirects.
    const u32 rootLen = strlen(sModsRootPath);
    if (rootLen == 0)
        return false;
    if (strncmp(path, sModsRootPath, rootLen) != 0)
        return false;
    return path[rootLen] == '\0' || path[rootLen] == '/';
}

bool HasStructuralLooseOverrides(const char *archiveBaseLower) {
    RefreshOverrideCacheState();
    if (!(Settings::Mgr::IsCreated() && Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_LOOSEARCHIVEOVERRIDES) == LOOSEARCHIVEOVERRIDES_ENABLED))
        return false;

    EnsureOverrideIndicesBuilt();
    if (sOverrideDatabase.taggedEntries == nullptr || sOverrideDatabase.taggedCount == 0)
        return false;
    if (archiveBaseLower == nullptr || archiveBaseLower[0] == '\0')
        return false;

    u16 tagId = 0;
    if (!FindArchiveTagId(sOverrideDatabase, archiveBaseLower, tagId))
        return false;

    u32 rangeStart = 0;
    u32 rangeEnd = 0;
    if (!FindArchiveTagRangeById(sOverrideDatabase, tagId, rangeStart, rangeEnd))
        return false;

    for (u32 i = rangeStart; i < rangeEnd; ++i) {
        const u16 flags = sOverrideDatabase.taggedEntries[i].flags;
        if ((flags & (OVERRIDEENTRYFLAG_IS_DELETE | OVERRIDEENTRYFLAG_HAS_SUBPATH)) != 0) {
            return true;
        }
    }
    return false;
}

bool ShouldApplyLooseOverrides(const char *path, char *archiveBaseLower, u32 archiveBaseLowerSize) {
    if (path == nullptr || archiveBaseLower == nullptr || archiveBaseLowerSize == 0)
        return false;
    RefreshOverrideCacheState();
    if (!(Settings::Mgr::IsCreated() && Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_LOOSEARCHIVEOVERRIDES) == LOOSEARCHIVEOVERRIDES_ENABLED))
        return false;
    // Loose files under the mods root are already redirected content, so never feed them back into archive patching.
    if (IsModsPath(path))
        return false;
    // Tagged member overrides only target compressed archive loads.
    if (!EndsWithIgnoreCase(path, ".szs"))
        return false;

    // Cheap gate only; index lookup happens after decompression.
    const char *base = FindBasename(path);
    if (base == nullptr)
        return false;

    const size_t baseLen = strlen(base);
    if (baseLen <= 4)
        return false;
    const size_t nameLen = baseLen - 4;
    if (nameLen == 0)
        return false;

    const size_t copyLen = (nameLen + 1 < archiveBaseLowerSize) ? nameLen : archiveBaseLowerSize - 1;
    memcpy(archiveBaseLower, base, copyLen);
    archiveBaseLower[copyLen] = '\0';
    ToLowerInPlace(archiveBaseLower);
    return true;
}

static u32 ApplyInPlaceLooseOverrides(u8 *archiveBase, U8Node *nodes, u32 nodeCount, u16 *nodeOverrideIndex, u32 *fileSlotCapacities, u32 *entryAppliedBits, u32 rangeStart) {
    if (archiveBase == nullptr || nodes == nullptr || nodeOverrideIndex == nullptr || fileSlotCapacities == nullptr || entryAppliedBits == nullptr) {
        return 0;
    }

    u32 patchedNodes = 0;
    for (u32 nodeIdx = 1; nodeIdx < nodeCount; ++nodeIdx) {
        const u16 idx = nodeOverrideIndex[nodeIdx];
        if (idx == kInvalidScratchIndex16)
            continue;
        if (((nodes[nodeIdx].typeName >> 24) != 0))
            continue;

        const TaggedOverrideEntry &entry = sOverrideDatabase.taggedEntries[idx];
        if (entry.size > fileSlotCapacities[nodeIdx]) {
            continue;
        }

        void *dest = archiveBase + nodes[nodeIdx].dataOffset;
        if (!ReadOverrideDataRange(entry.sourcePathOffset, entry.sourceEntryNum, entry.flags, entry.dataOffset, dest, entry.size, 0)) {
            continue;
        }
        if (entry.size < nodes[nodeIdx].dataSize) {
            memset(reinterpret_cast<u8 *>(dest) + entry.size, 0, nodes[nodeIdx].dataSize - entry.size);
        }
        nodes[nodeIdx].dataSize = entry.size;
        OS::DCStoreRange(dest, entry.size);
        if (entryAppliedBits != nullptr) {
            entryAppliedBits[(idx - rangeStart) >> 5] |= (1u << ((idx - rangeStart) & 31));
        }
        ++patchedNodes;
    }

    if (patchedNodes > 0) {
        OS::DCStoreRange(nodes, nodeCount * sizeof(U8Node));
    }
    return patchedNodes;
}

static u32 CountInPlaceOversizedOverrides(const U8Node *nodes, u32 nodeCount, const u16 *nodeOverrideIndex, const u32 *fileSlotCapacities) {
    if (nodes == nullptr || nodeOverrideIndex == nullptr || fileSlotCapacities == nullptr)
        return 0;

    u32 oversizedNodes = 0;
    for (u32 nodeIdx = 1; nodeIdx < nodeCount; ++nodeIdx) {
        const u16 idx = nodeOverrideIndex[nodeIdx];
        if (idx == kInvalidScratchIndex16)
            continue;
        if (((nodes[nodeIdx].typeName >> 24) != 0))
            continue;
        if (sOverrideDatabase.taggedEntries[idx].size > fileSlotCapacities[nodeIdx]) {
            ++oversizedNodes;
        }
    }
    return oversizedNodes;
}

bool ApplyLooseOverrides(const char *archiveBaseLower, u8 *&archiveBase, u32 &archiveSize, EGG::Heap *sourceHeap, EGG::Heap *&archiveHeap, u32 *outAppliedOverrides, u32 *outPatchedNodes,
  u32 *outMissingOverrides, const u8 *compressedData) {
    if (outAppliedOverrides != nullptr)
        *outAppliedOverrides = 0;
    if (outPatchedNodes != nullptr)
        *outPatchedNodes = 0;
    if (outMissingOverrides != nullptr)
        *outMissingOverrides = 0;
    RefreshOverrideCacheState();
    if (!(Settings::Mgr::IsCreated() && Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_LOOSEARCHIVEOVERRIDES) == LOOSEARCHIVEOVERRIDES_ENABLED))
        return false;

    // Resolve the tag bucket, match entries to U8 nodes, then patch in place or repack.
    // Applied override count can differ from patched nodes when a basename fans out.
    EnsureOverrideIndicesBuilt();
    if (sOverrideDatabase.taggedEntries == nullptr || sOverrideDatabase.taggedCount == 0)
        return false;
    if (archiveBase == nullptr || archiveBaseLower == nullptr || archiveBaseLower[0] == '\0')
        return false;
    if (sourceHeap == nullptr) {
        return false;
    }
    if (archiveHeap == nullptr) {
        archiveHeap = sourceHeap;
    }

    u16 tagId = 0;
    if (!FindArchiveTagId(sOverrideDatabase, archiveBaseLower, tagId)) {
        return false;
    }

    u32 rangeStart = 0;
    u32 rangeEnd = 0;
    if (!FindArchiveTagRangeById(sOverrideDatabase, tagId, rangeStart, rangeEnd)) {
        return false;
    }
    const u32 taggedCandidates = rangeEnd - rangeStart;

    ARC::Handle handle;
    if (!ARC::InitHandle(archiveBase, &handle)) {
        return false;
    }

    ARC::Header *header = reinterpret_cast<ARC::Header *>(archiveBase);
    U8Node *nodes = reinterpret_cast<U8Node *>(archiveBase + header->nodeOffset);
    const u32 nodeCount = nodes[0].dataSize;
    if (nodeCount == 0) {
        return false;
    }

    char *stringTable = reinterpret_cast<char *>(nodes + nodeCount);
    if (!EnsureLooseOverrideScratchCapacity(nodeCount, taggedCandidates, nodeCount, sourceHeap)) {
        return false;
    }
    u16 *nodeOverrideIndex = sLooseOverrideScratch.nodeOverrideIndex;
    u32 *entryAppliedBits = sLooseOverrideScratch.entryAppliedBits;
    u16 *basenameHashHeads16 = sLooseOverrideScratch.basenameHashHeads16;
    u16 *basenameHashNext16 = sLooseOverrideScratch.basenameHashNext16;
    s32 *basenameHashHeads32 = sLooseOverrideScratch.basenameHashHeads32;
    s32 *basenameHashNext32 = sLooseOverrideScratch.basenameHashNext32;
    const bool useWideBasenameIndices = sLooseOverrideScratch.useWideBasenameIndices;
    const u32 basenameHashCapacity = sLooseOverrideScratch.basenameHashCapacity;
    u32 *fileNodeOrder = sLooseOverrideScratch.repackOffsets;
    u32 *fileSlotCapacities = sLooseOverrideScratch.repackSizes;
    u32 *repackOffsets = sLooseOverrideScratch.repackOffsets;
    u32 *repackSizes = sLooseOverrideScratch.repackSizes;
    u32 *repackOriginalSizes = sLooseOverrideScratch.repackOriginalSizes;
    u32 *repackOrder = sLooseOverrideScratch.repackOrder;

    memset(nodeOverrideIndex, 0xFF, sizeof(u16) * nodeCount);
    if (entryAppliedBits != nullptr) {
        memset(entryAppliedBits, 0, sizeof(u32) * ((taggedCandidates + 31) >> 5));
    }
    if (useWideBasenameIndices) {
        BuildArchiveBasenameLookup32(nodes, nodeCount, stringTable, basenameHashHeads32, basenameHashCapacity, basenameHashNext32);
    } else {
        BuildArchiveBasenameLookup16(nodes, nodeCount, stringTable, basenameHashHeads16, basenameHashCapacity, basenameHashNext16);
    }
    BuildArchiveFileSlotCapacities(nodes, nodeCount, archiveSize, fileNodeOrder, fileSlotCapacities);

    EGG::Heap *structuralTempHeap = (System::sInstance != nullptr ? static_cast<EGG::Heap *>(System::sInstance->heap) : static_cast<EGG::Heap *>(nullptr));
    if (structuralTempHeap == nullptr)
        structuralTempHeap = sourceHeap;
    u8 *nodeDeleteFlags = nullptr;
    PendingStructuralAddCandidate *structuralAddCandidates = nullptr;
    if (structuralTempHeap != nullptr) {
        nodeDeleteFlags = EGG::Heap::alloc<u8>(nodeCount, 0x20, structuralTempHeap);
        structuralAddCandidates = EGG::Heap::alloc<PendingStructuralAddCandidate>(sizeof(PendingStructuralAddCandidate) * taggedCandidates, 0x20, structuralTempHeap);
    }
    if (nodeDeleteFlags == nullptr || structuralAddCandidates == nullptr) {
        FreeStructuralMatchTemps(nodeDeleteFlags, structuralAddCandidates, structuralTempHeap);
        return false;
    }
    memset(nodeDeleteFlags, 0, nodeCount);

    bool anyOverrides = false;
    bool hasStructuralChanges = false;
    u32 missingOverrides = 0;
    u32 structuralAddCandidateCount = 0;

    // Build the node -> override table. Basename-only entries fan out by design.
    for (u32 i = rangeStart; i < rangeEnd; ++i) {
        const TaggedOverrideEntry &entry = sOverrideDatabase.taggedEntries[i];
        char matchName[OVERRIDE_MAX_PATH];
        if (!GetTaggedEntryMatchName(entry, matchName, sizeof(matchName)) || matchName[0] == '\0') {
            continue;
        }
        const bool isDelete = (entry.flags & OVERRIDEENTRYFLAG_IS_DELETE) != 0;

        if ((entry.flags & OVERRIDEENTRYFLAG_HAS_SUBPATH) != 0) {
            s32 entryNum = ARC::ConvertPathToEntrynum(&handle, matchName);
            if (entryNum < 0) {
                if (!isDelete) {
                    const char *slash = FindLastChar(matchName, '/');
                    u16 parentDirIndex = 0;
                    bool canAddStructuralFile = true;
                    if (slash != nullptr) {
                        char parentPath[OVERRIDE_MAX_PATH];
                        const u32 parentLen = static_cast<u32>(slash - matchName);
                        if (parentLen == 0 || parentLen + 1 > sizeof(parentPath)) {
                            canAddStructuralFile = false;
                        } else {
                            memcpy(parentPath, matchName, parentLen);
                            parentPath[parentLen] = '\0';
                            const s32 parentEntryNum = ARC::ConvertPathToEntrynum(&handle, parentPath);
                            if (parentEntryNum < 0 || ((nodes[parentEntryNum].typeName >> 24) != 0) == 0) {
                                canAddStructuralFile = false;
                            } else {
                                parentDirIndex = static_cast<u16>(parentEntryNum);
                            }
                        }
                    }

                    if (canAddStructuralFile && structuralAddCandidateCount < taggedCandidates) {
                        structuralAddCandidates[structuralAddCandidateCount].parentDirIndex = parentDirIndex;
                        structuralAddCandidates[structuralAddCandidateCount].overrideIndex = static_cast<u16>(i);
                        ++structuralAddCandidateCount;
                        anyOverrides = true;
                        hasStructuralChanges = true;
                        continue;
                    }
                }

                // Count it as missing so logs can tell "override exists on disk" from "archive actually contains that node".
                ++missingOverrides;
                continue;
            }
            if (((nodes[entryNum].typeName >> 24) != 0)) {
                // A matching directory path is still unusable because only file payload nodes can be replaced.
                ++missingOverrides;
                continue;
            }
            nodeOverrideIndex[entryNum] = static_cast<u16>(i);
            nodeDeleteFlags[entryNum] = isDelete ? 1 : 0;
            if (isDelete)
                hasStructuralChanges = true;
            anyOverrides = true;
        } else {
            const u32 matchCount = useWideBasenameIndices
              ? MatchArchiveBasenameOverride32(nodes, stringTable, basenameHashHeads32, basenameHashNext32, basenameHashCapacity, matchName, static_cast<u16>(i), nodeOverrideIndex)
              : MatchArchiveBasenameOverride16(nodes, stringTable, basenameHashHeads16, basenameHashNext16, basenameHashCapacity, matchName, static_cast<u16>(i), nodeOverrideIndex);
            if (matchCount == 0) {
                ++missingOverrides;
                continue;
            }
            if (isDelete) {
                hasStructuralChanges = true;
                for (u32 nodeIdx = 1; nodeIdx < nodeCount; ++nodeIdx) {
                    if (nodeOverrideIndex[nodeIdx] == static_cast<u16>(i)) {
                        nodeDeleteFlags[nodeIdx] = 1;
                    }
                }
            } else {
                for (u32 nodeIdx = 1; nodeIdx < nodeCount; ++nodeIdx) {
                    if (nodeOverrideIndex[nodeIdx] == static_cast<u16>(i)) {
                        nodeDeleteFlags[nodeIdx] = 0;
                    }
                }
            }
            anyOverrides = true;
        }
    }

    if (!anyOverrides) {
        FreeStructuralMatchTemps(nodeDeleteFlags, structuralAddCandidates, structuralTempHeap);

        if (outAppliedOverrides != nullptr)
            *outAppliedOverrides = 0;
        if (outPatchedNodes != nullptr)
            *outPatchedNodes = 0;
        if (outMissingOverrides != nullptr)
            *outMissingOverrides = missingOverrides;
        return false;
    }

    if (hasStructuralChanges) {
        const bool rebuilt = RebuildArchiveWithStructuralOverrides(archiveBaseLower, archiveBase, archiveSize, sourceHeap, archiveHeap, header, nodes, nodeCount, nodeOverrideIndex, nodeDeleteFlags,
          structuralAddCandidates, structuralAddCandidateCount, rangeStart, taggedCandidates, entryAppliedBits, missingOverrides, outAppliedOverrides, outPatchedNodes, outMissingOverrides);

        FreeStructuralMatchTemps(nodeDeleteFlags, structuralAddCandidates, structuralTempHeap);
        return rebuilt;
    }

    FreeStructuralMatchTemps(nodeDeleteFlags, structuralAddCandidates, structuralTempHeap);

    bool needsRepack = false;
    for (u32 nodeIdx = 1; nodeIdx < nodeCount; ++nodeIdx) {
        const u16 idx = nodeOverrideIndex[nodeIdx];
        if (idx == kInvalidScratchIndex16)
            continue;
        if (((nodes[nodeIdx].typeName >> 24) != 0))
            continue;
        // In-place growth is safe as long as the replacement stays inside this
        // node's real byte slot up to the next file payload.
        if (sOverrideDatabase.taggedEntries[idx].size > fileSlotCapacities[nodeIdx]) {
            needsRepack = true;
            break;
        }
    }

    u32 patchedNodes = 0;
    if (!needsRepack) {
        // Fast path: overwrite payloads in place and zero-fill shrink leftovers.
        patchedNodes = ApplyInPlaceLooseOverrides(archiveBase, nodes, nodeCount, nodeOverrideIndex, fileSlotCapacities, entryAppliedBits, rangeStart);

        const u32 appliedOverrides = CountAppliedEntries(entryAppliedBits, taggedCandidates);

        if (outAppliedOverrides != nullptr)
            *outAppliedOverrides = appliedOverrides;
        if (outPatchedNodes != nullptr)
            *outPatchedNodes = patchedNodes;
        if (outMissingOverrides != nullptr)
            *outMissingOverrides = missingOverrides;
        return appliedOverrides > 0;
    }

    const u32 dataStart = GetFileDataStart(header);
    // Repack keeps metadata and rewrites the payload region.
    if (dataStart == 0 || dataStart > archiveSize) {
        return false;
    }

    u32 totalDataSize = 0;
    for (u32 nodeIdx = 1; nodeIdx < nodeCount; ++nodeIdx) {
        if (((nodes[nodeIdx].typeName >> 24) != 0))
            continue;
        const u16 idx = nodeOverrideIndex[nodeIdx];
        u32 size = nodes[nodeIdx].dataSize;
        if (idx != kInvalidScratchIndex16) {
            size = sOverrideDatabase.taggedEntries[idx].size;
        }
        totalDataSize += nw4r::ut::RoundUp(size, 0x20);
    }

    const u32 originalArchiveSize = archiveSize;
    u32 newSize = dataStart + totalDataSize;
    newSize = nw4r::ut::RoundUp(newSize, 0x20);

    const u32 growth = (newSize > archiveSize) ? (newSize - archiveSize) : 0;
    EGG::Heap *repackHeap = archiveHeap;

    EGG::Heap *candidates[3];
    candidates[0] = RKSystem::mInstance.EGGRootMEM2;
    candidates[1] = RKSystem::mInstance.EGGRootMEM1;
    candidates[2] = (System::sInstance != nullptr ? static_cast<EGG::Heap *>(System::sInstance->heap) : static_cast<EGG::Heap *>(nullptr));

    // Prefer a roomier heap; source-heap growth stays capped.
    for (u32 i = 0; i < 3; ++i) {
        EGG::Heap *candidate = candidates[i];
        if (candidate == nullptr || candidate == archiveHeap)
            continue;
        const u32 available = candidate->getAllocatableSize(0x20);
        if (available < newSize)
            continue;
        repackHeap = candidate;
        break;
    }

    const bool allowSourceHeap = (growth <= kOverrideMaxGrowthOnSourceHeap);
    bool triedSourceHeap = false;
    u8 *newBuffer = nullptr;
    bool useSameHeapRepack = false;
    bool repackPartialFailure = false;
    u32 repackOrderCount = 0;

    if (repackHeap == archiveHeap && allowSourceHeap && compressedData != nullptr) {
        // Same-heap repack is only safe when every file moves forward and no
        // override shrinks after later files have been relocated. In that narrow
        // case we can free the old archive, decompress the original SZS back into
        // a new larger buffer on the same heap, and then move files downward from
        // highest original offset to lowest without clobbering unread data.
        memset(repackOffsets, 0, sizeof(u32) * nodeCount);
        memset(repackSizes, 0, sizeof(u32) * nodeCount);
        memset(repackOriginalSizes, 0, sizeof(u32) * nodeCount);
        memset(repackOrder, 0, sizeof(u32) * nodeCount);
        u32 plannedOffset = dataStart;
        bool allOffsetsForward = true;
        bool hasShrinkOverride = false;
        for (u32 nodeIdx = 1; nodeIdx < nodeCount; ++nodeIdx) {
            if (((nodes[nodeIdx].typeName >> 24) != 0))
                continue;
            plannedOffset = nw4r::ut::RoundUp(plannedOffset, 0x20);
            repackOffsets[nodeIdx] = plannedOffset;
            const u16 idx = nodeOverrideIndex[nodeIdx];
            repackOriginalSizes[nodeIdx] = nodes[nodeIdx].dataSize;
            const u32 plannedSize = (idx != kInvalidScratchIndex16) ? sOverrideDatabase.taggedEntries[idx].size : nodes[nodeIdx].dataSize;
            repackSizes[nodeIdx] = plannedSize;
            repackOrder[repackOrderCount++] = nodeIdx;
            if (plannedOffset < nodes[nodeIdx].dataOffset) {
                allOffsetsForward = false;
            }
            if (idx != kInvalidScratchIndex16 && plannedSize < nodes[nodeIdx].dataSize) {
                // Same-heap repack cannot safely recover from a failed shrink override after later files move.
                hasShrinkOverride = true;
            }
            plannedOffset += nw4r::ut::RoundUp(plannedSize, 0x20);
        }
        useSameHeapRepack = allOffsetsForward && !hasShrinkOverride;
        if (!useSameHeapRepack) {
            repackOrderCount = 0;
        } else {
            // Same-heap repack must move files from the highest original offset downward.
            for (u32 i = 1; i < repackOrderCount; ++i) {
                const u32 keyNode = repackOrder[i];
                const u32 keyOffset = nodes[keyNode].dataOffset;
                u32 j = i;
                while (j > 0) {
                    const u32 prevNode = repackOrder[j - 1];
                    if (nodes[prevNode].dataOffset >= keyOffset)
                        break;
                    repackOrder[j] = prevNode;
                    --j;
                }
                repackOrder[j] = keyNode;
            }
        }
    }

    if (useSameHeapRepack) {
        // Free first, then recreate from compressed data; the old decompressed buffer has no headroom for growth.
        EGG::Heap::free(archiveBase, sourceHeap);
        archiveBase = nullptr;
        newBuffer = static_cast<u8 *>(EGG::Heap::alloc(newSize, 0x20, repackHeap));
        triedSourceHeap = true;
        if (newBuffer != nullptr) {
            EGG::Decomp::decodeSZS(const_cast<u8 *>(compressedData), newBuffer);
            if (newSize > originalArchiveSize) {
                memset(newBuffer + originalArchiveSize, 0, newSize - originalArchiveSize);
            }
        }
    } else if (repackHeap != archiveHeap || allowSourceHeap) {
        newBuffer = static_cast<u8 *>(EGG::Heap::alloc(newSize, 0x20, repackHeap));
    }
    if (newBuffer == nullptr && repackHeap != archiveHeap) {
        if (allowSourceHeap) {
            repackHeap = archiveHeap;
            newBuffer = static_cast<u8 *>(EGG::Heap::alloc(newSize, 0x20, repackHeap));
            triedSourceHeap = true;
        }
    }
    if (newBuffer == nullptr && repackHeap == archiveHeap && !triedSourceHeap && allowSourceHeap) {
        newBuffer = static_cast<u8 *>(EGG::Heap::alloc(newSize, 0x20, repackHeap));
        triedSourceHeap = true;
    }
    if (newBuffer == nullptr) {
        if (archiveBase == nullptr && compressedData != nullptr) {
            // Same-heap repack may already have released the old archive, so rebuild the original before bailing out.
            archiveBase = static_cast<u8 *>(EGG::Heap::alloc(originalArchiveSize, 0x20, sourceHeap));
            if (archiveBase != nullptr) {
                EGG::Decomp::decodeSZS(const_cast<u8 *>(compressedData), archiveBase);
                archiveHeap = sourceHeap;
                archiveSize = originalArchiveSize;
            }
        }
        if (archiveBase != nullptr) {
            ARC::Header *fallbackHeader = reinterpret_cast<ARC::Header *>(archiveBase);
            U8Node *fallbackNodes = reinterpret_cast<U8Node *>(archiveBase + fallbackHeader->nodeOffset);
            const u32 oversizedNodes = CountInPlaceOversizedOverrides(fallbackNodes, nodeCount, nodeOverrideIndex, fileSlotCapacities);
            if (oversizedNodes > 0) {
                if (outAppliedOverrides != nullptr)
                    *outAppliedOverrides = 0;
                if (outPatchedNodes != nullptr)
                    *outPatchedNodes = 0;
                if (outMissingOverrides != nullptr)
                    *outMissingOverrides = missingOverrides;
                return false;
            }
            patchedNodes = ApplyInPlaceLooseOverrides(archiveBase, fallbackNodes, nodeCount, nodeOverrideIndex, fileSlotCapacities, entryAppliedBits, rangeStart);

            const u32 appliedOverrides = CountAppliedEntries(entryAppliedBits, taggedCandidates);

            if (patchedNodes > 0) {
                if (outAppliedOverrides != nullptr)
                    *outAppliedOverrides = appliedOverrides;
                if (outPatchedNodes != nullptr)
                    *outPatchedNodes = patchedNodes;
                if (outMissingOverrides != nullptr)
                    *outMissingOverrides = missingOverrides;
                return true;
            }
        }
        if (outAppliedOverrides != nullptr)
            *outAppliedOverrides = 0;
        if (outPatchedNodes != nullptr)
            *outPatchedNodes = 0;
        if (outMissingOverrides != nullptr)
            *outMissingOverrides = missingOverrides;
        return false;
    }

    if (!useSameHeapRepack) {
        // Copy the untouched metadata prefix now; file payloads get rewritten into their new aligned slots below.
        memcpy(newBuffer, archiveBase, dataStart);
    }
    ARC::Header *newHeader = reinterpret_cast<ARC::Header *>(newBuffer);
    newHeader->fileOffset = dataStart;
    U8Node *newNodes = reinterpret_cast<U8Node *>(newBuffer + newHeader->nodeOffset);

    u32 writeOffset = dataStart;
    if (useSameHeapRepack) {
        for (u32 orderIdx = 0; orderIdx < repackOrderCount; ++orderIdx) {
            const u32 nodeIdx = repackOrder[orderIdx];
            const u32 oldOffset = newNodes[nodeIdx].dataOffset;
            const u32 oldSize = newNodes[nodeIdx].dataSize;
            const u32 newFileSize = repackSizes[nodeIdx];
            const u32 newOffset = repackOffsets[nodeIdx];

            if (newOffset != oldOffset) {
                // Same-heap relocation can overlap source and destination ranges, so `memmove` is required.
                memmove(newBuffer + newOffset, newBuffer + oldOffset, oldSize);
            }

            newNodes[nodeIdx].dataOffset = newOffset;
            newNodes[nodeIdx].dataSize = newFileSize;
        }

        // Persist moved source data before invalidating cache lines for external reads.
        OS::DCStoreRange(newBuffer, newSize);

        for (u32 orderIdx = 0; orderIdx < repackOrderCount; ++orderIdx) {
            const u32 nodeIdx = repackOrder[orderIdx];
            const u16 idx = nodeOverrideIndex[nodeIdx];
            if (idx == kInvalidScratchIndex16)
                continue;

            const TaggedOverrideEntry &entry = sOverrideDatabase.taggedEntries[idx];
            const u32 oldSize = repackOriginalSizes[nodeIdx];
            const u32 newOffset = repackOffsets[nodeIdx];

            if (!ReadOverrideDataRange(entry.sourcePathOffset, entry.sourceEntryNum, entry.flags, entry.dataOffset, newBuffer + newOffset, entry.size, 0)) {
                // Keep metadata internally consistent; the partial repack is discarded below.
                newNodes[nodeIdx].dataSize = oldSize;
                repackPartialFailure = true;
                continue;
            }
            if (entryAppliedBits != nullptr) {
                entryAppliedBits[(idx - rangeStart) >> 5] |= (1u << ((idx - rangeStart) & 31));
            }
            ++patchedNodes;
        }

        writeOffset = dataStart + totalDataSize;
    } else {
        for (u32 nodeIdx = 1; nodeIdx < nodeCount; ++nodeIdx) {
            if (((nodes[nodeIdx].typeName >> 24) != 0))
                continue;

            const u16 idx = nodeOverrideIndex[nodeIdx];
            const u32 oldOffset = nodes[nodeIdx].dataOffset;
            const u32 oldSize = nodes[nodeIdx].dataSize;
            bool useOverride = (idx != kInvalidScratchIndex16);
            u32 newFileSize = useOverride ? sOverrideDatabase.taggedEntries[idx].size : oldSize;

            writeOffset = nw4r::ut::RoundUp(writeOffset, 0x20);
            const u32 alignedSize = nw4r::ut::RoundUp(newFileSize, 0x20);
            if (writeOffset + alignedSize > newSize) {
                // Recover by copying the original member instead of throwing away the entire repack.
                useOverride = false;
                newFileSize = oldSize;
                repackPartialFailure = true;
            }

            newNodes[nodeIdx].dataOffset = writeOffset;
            if (useOverride) {
                const TaggedOverrideEntry &entry = sOverrideDatabase.taggedEntries[idx];
                if (!ReadOverrideDataRange(entry.sourcePathOffset, entry.sourceEntryNum, entry.flags, entry.dataOffset, newBuffer + writeOffset, entry.size, 0)) {
                    // Keep the staging buffer parseable; the partial repack is discarded below.
                    useOverride = false;
                    newFileSize = oldSize;
                    repackPartialFailure = true;
                } else {
                    if (entryAppliedBits != nullptr) {
                        entryAppliedBits[(idx - rangeStart) >> 5] |= (1u << ((idx - rangeStart) & 31));
                    }
                    ++patchedNodes;
                }
            }

            if (!useOverride) {
                memcpy(newBuffer + writeOffset, archiveBase + oldOffset, oldSize);
            }

            newNodes[nodeIdx].dataSize = newFileSize;
            const u32 paddedSize = nw4r::ut::RoundUp(newFileSize, 0x20);
            if (paddedSize > newFileSize) {
                memset(newBuffer + writeOffset + newFileSize, 0, paddedSize - newFileSize);
            }
            writeOffset += paddedSize;
        }
    }

    const u32 appliedOverrides = CountAppliedEntries(entryAppliedBits, taggedCandidates);
    if (repackPartialFailure) {
        if (useSameHeapRepack && compressedData != nullptr) {
            EGG::Decomp::decodeSZS(const_cast<u8 *>(compressedData), newBuffer);
            if (newSize > originalArchiveSize) {
                memset(newBuffer + originalArchiveSize, 0, newSize - originalArchiveSize);
            }
            archiveBase = newBuffer;
            archiveSize = originalArchiveSize;
            archiveHeap = repackHeap;
            OS::DCStoreRange(archiveBase, archiveSize);
        } else {
            EGG::Heap::free(newBuffer, repackHeap);
        }
        if (outAppliedOverrides != nullptr)
            *outAppliedOverrides = appliedOverrides;
        if (outPatchedNodes != nullptr)
            *outPatchedNodes = patchedNodes;
        if (outMissingOverrides != nullptr)
            *outMissingOverrides = missingOverrides;
        return false;
    }

    u32 finalSize = nw4r::ut::RoundUp(writeOffset, 0x20);
    if (finalSize > newSize)
        finalSize = newSize;
    if (!useSameHeapRepack && finalSize < newSize) {
        memset(newBuffer + finalSize, 0, newSize - finalSize);
    }
    OS::DCStoreRange(newBuffer, finalSize);

    if (!useSameHeapRepack) {
        EGG::Heap::free(archiveBase, sourceHeap);
    }
    archiveBase = newBuffer;
    archiveSize = finalSize;
    archiveHeap = repackHeap;

    if (outAppliedOverrides != nullptr)
        *outAppliedOverrides = appliedOverrides;
    if (outPatchedNodes != nullptr)
        *outPatchedNodes = patchedNodes;
    if (outMissingOverrides != nullptr)
        *outMissingOverrides = missingOverrides;
    return appliedOverrides > 0;
}

static void RejectArchive(ArchiveFile *file, const char *path, const char *reason) {
    OS::Report("[Pulsar] Cannot load %s: %s\n", path != nullptr ? path : "(unknown)", reason);
    if (file->compressedArchive != nullptr && file->dumpHeap != nullptr) {
        EGG::Heap::free(file->compressedArchive, file->dumpHeap);
    }
    file->compressedArchive = nullptr;
    file->compressedArchiveSize = 0;
    file->dumpHeap = nullptr;
    file->archive = nullptr;
    file->rawArchive = nullptr;
    file->archiveSize = 0;
    file->archiveHeap = nullptr;
    file->status = ARCHIVE_STATUS_NONE;
}

static void MountLoadedArchive(ArchiveFile *file, EGG::Heap *heap) {
    file->archive = nullptr;
    if (file->rawArchive != nullptr) {
        file->archive = EGG::Archive::Mount(file->rawArchive, heap, 4);
        if (file->archive == nullptr)
            file->Unmount();
    }
    file->status = file->archive != nullptr ? ARCHIVE_STATUS_MOUNTED : ARCHIVE_STATUS_NONE;
}

static void ArchiveFileLoadOverride(ArchiveFile *file, const char *path, EGG::Heap *mountHeap, bool isCompressed, s32 allocDirection, EGG::Heap *dumpHeap, EGG::Archive::FileInfo *info) {
    // Normalize MKW's UI fallback quirk: a localized UI request can be followed by suffix-only `.szs`.
    // Whole-file redirects happen before rip/decompress so plain loose replacements skip member patching.
    char normalizedPath[OVERRIDE_MAX_PATH];
    const char *requestedPath = path;
    if (path != nullptr) {
        const char *base = FindBasename(path);
        if (base != nullptr && strcmp(base, ".szs") == 0 && strncmp(sLastUIArchiveBase, "/Scene/UI/", 10) == 0) {
            // MKW sometimes follows a localized request with a suffix-only `.szs` request; restore the cached basename.
            const int written = snprintf(normalizedPath, sizeof(normalizedPath), "%s.szs", sLastUIArchiveBase);
            if (written > 0 && static_cast<u32>(written) < sizeof(normalizedPath)) {
                requestedPath = normalizedPath;
            }
            sLastUIArchiveBase[0] = '\0';
        } else if (strncmp(path, "/Scene/UI/", 10) == 0 && EndsWithIgnoreCase(path, ".szs")) {
            const char *dot = FindLastChar(path, '.');
            const char *underscore = dot;
            while (underscore != nullptr && underscore > path && underscore[-1] != '_' && underscore[-1] != '/') {
                --underscore;
            }
            if (dot != nullptr && underscore != nullptr && underscore > path && underscore[-1] == '_') {
                const u32 suffixLen = static_cast<u32>(dot - underscore);
                const u32 prefixLen = static_cast<u32>((underscore - 1) - path);
                // Cache only short locale/style suffix forms such as `_E`; longer names are treated as real basenames.
                if (suffixLen > 0 && suffixLen <= 3 && prefixLen + 1 <= sizeof(sLastUIArchiveBase)) {
                    memcpy(sLastUIArchiveBase, path, prefixLen);
                    sLastUIArchiveBase[prefixLen] = '\0';
                } else {
                    sLastUIArchiveBase[0] = '\0';
                }
            } else {
                sLastUIArchiveBase[0] = '\0';
            }
        }
    }
    char resolvedPath[OVERRIDE_MAX_PATH];
    bool redirected = false;
    s32 sourceEntryNum = kInvalidDVDEntryNum;
    const char *finalPath = ResolveWholeFileOverride(requestedPath, resolvedPath, sizeof(resolvedPath), &redirected, &sourceEntryNum);

    if ((isCompressed == 0) || (dumpHeap == nullptr)) {
        dumpHeap = mountHeap;
    }

    const bool fromTail = isCompressed || allocDirection < 0;
    if (file->status == ARCHIVE_STATUS_NONE) {
        const EGG::DvdRipper::EAllocDirection ripAlloc = fromTail ? EGG::DvdRipper::ALLOC_FROM_TAIL : EGG::DvdRipper::ALLOC_FROM_HEAD;
        const char *ripPath = sourceEntryNum >= 0 ? requestedPath : finalPath;
        file->compressedArchive = EGG::DvdRipper::LoadToMainRAM(ripPath, nullptr, dumpHeap, ripAlloc, 0, nullptr, &file->compressedArchiveSize);
        if (file->compressedArchive != nullptr) {
            file->dumpHeap = dumpHeap;
            file->status = ARCHIVE_STATUS_DUMPED;
        }
    }

    for (;;) {
        if (file->status == ARCHIVE_STATUS_DUMPED) {
            if (isCompressed)
                file->Decompress(requestedPath, mountHeap, info);
            else if (!IsValidArchive(static_cast<const u8 *>(file->compressedArchive), file->compressedArchiveSize))
                RejectArchive(file, finalPath, "invalid U8 archive");
            else
                file->SetDumpToDecompressed();
        }
        if (file->status == ARCHIVE_STATUS_DECOMPRESSED)
            MountLoadedArchive(file, mountHeap);
        if (file->status != ARCHIVE_STATUS_NONE || !redirected)
            return;

        // DvdFile::open(path) would redirect the retry to the same broken override.
        OS::Report("[Pulsar] Archive override failed: %s, retrying %s\n", finalPath, requestedPath);
        redirected = false;
        finalPath = requestedPath;
        const s32 entry = DVD::ConvertPathToEntryNum(requestedPath);
        u8 *data;
        if (entry < 0 || !ReadDVDFileFromSource(requestedPath, entry, data, file->compressedArchiveSize, dumpHeap, fromTail ? -0x20 : 0x20))
            return;
        file->compressedArchive = data;
        file->dumpHeap = dumpHeap;
        file->status = ARCHIVE_STATUS_DUMPED;
    }
}
kmBranch(0x80518e10, ArchiveFileLoadOverride);

bool AreLooseArchiveOverridesEnabledForDebug() {
    RefreshOverrideCacheState();
    return (Settings::Mgr::IsCreated() && Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_LOOSEARCHIVEOVERRIDES) == LOOSEARCHIVEOVERRIDES_ENABLED);
}

bool GetLooseBRSAROverrideSizes(u32 fileId, u32 &outFileSize, u32 &outWaveDataSize) {
    outFileSize = 0;
    outWaveDataSize = 0;

    BRSAROverrideLayout layout;
    BRSAROverrideSlot *entry = nullptr;
    if (!ResolveLooseBRSAROverride(fileId, entry, layout))
        return false;

    outFileSize = layout.fileSize;
    outWaveDataSize = layout.waveSize;
    return true;
}

bool ReadLooseBRSAROverrideRange(u32 fileId, void *dest, u32 size, bool waveData) {
    if (dest == nullptr || size == 0)
        return false;

    BRSAROverrideLayout layout;
    BRSAROverrideSlot *entry = nullptr;
    if (!ResolveLooseBRSAROverride(fileId, entry, layout))
        return false;

    const u32 readOffset = waveData ? layout.waveOffset : 0;
    const u32 expectedSize = waveData ? layout.waveSize : layout.fileSize;
    if (expectedSize != size || (waveData && readOffset == 0))
        return false;

    return ReadOverrideDataRange(entry->sourcePathOffset, entry->sourceEntryNum, entry->flags, entry->dataOffset, dest, size, readOffset);
}

u32 GetLooseArchiveOverrideFileCount() {
    RefreshOverrideCacheState();
    if (!(Settings::Mgr::IsCreated() && Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_LOOSEARCHIVEOVERRIDES) == LOOSEARCHIVEOVERRIDES_ENABLED))
        return 0;

    EnsureOverrideIndicesBuilt();
    return sOverrideDatabase.taggedCount + sOverrideDatabase.wholeFileCount + sOverrideDatabase.brsarCount;
}

static EGG::Heap *SelectStructuralDecodeScratchHeap(const char *archiveBaseLower, u32 allocSize, EGG::Heap *archiveHeap, EGG::Heap *dumpHeap) {
    if (!HasStructuralLooseOverrides(archiveBaseLower))
        return nullptr;

    EGG::Heap *candidates[3];
    candidates[0] = dumpHeap;
    candidates[1] = RKSystem::mInstance.EGGRootMEM2;
    candidates[2] = RKSystem::mInstance.EGGRootMEM1;

    for (u32 i = 0; i < 3; ++i) {
        EGG::Heap *candidate = candidates[i];
        if (candidate == nullptr || candidate == archiveHeap)
            continue;
        bool alreadyChecked = false;
        for (u32 j = 0; j < i; ++j) {
            if (candidates[j] == candidate)
                alreadyChecked = true;
        }
        if (alreadyChecked)
            continue;

        const u32 available = candidate->getAllocatableSize(0x20);
        if (available >= allocSize)
            return candidate;
    }

    return nullptr;
}

static void SafeDecompress(ArchiveFile *file, const char *path, EGG::Heap *heap, EGG::Archive::FileInfo *info) {
    u8 *compressedData = static_cast<u8 *>(file->compressedArchive);
    if (compressedData == nullptr || file->compressedArchiveSize <= 0x10 || memcmp(compressedData, "Yaz", 3) != 0) {
        RejectArchive(file, path, "invalid Yaz header");
        return;
    }

    const u32 expandSize = EGG::Decomp::getExpandSize(compressedData);
    if (!IsValidExpandSize(expandSize)) {
        RejectArchive(file, path, "invalid expanded size");
        return;
    }

    char archiveBaseLower[OVERRIDE_MAX_NAME];
    archiveBaseLower[0] = '\0';
    // Skip index work for non-SZS loads before selecting a scratch heap.
    const bool canApplyOverrides = ShouldApplyLooseOverrides(path, archiveBaseLower, sizeof(archiveBaseLower));
    const u32 allocSize = nw4r::ut::RoundUp(expandSize, 0x20);
    EGG::Heap *archiveHeap = nullptr;
    EGG::Heap *sourceArchiveHeap = nullptr;
    u8 *decompressedBuffer = nullptr;
    if (canApplyOverrides) {
        sourceArchiveHeap = SelectStructuralDecodeScratchHeap(archiveBaseLower, allocSize, heap, file->dumpHeap);
    }
    if (sourceArchiveHeap != nullptr) {
        archiveHeap = heap;
        decompressedBuffer = static_cast<u8 *>(EGG::Heap::alloc(allocSize, 0x20, sourceArchiveHeap));
    }
    if (decompressedBuffer == nullptr) {
        sourceArchiveHeap = heap;
        decompressedBuffer = static_cast<u8 *>(EGG::Heap::alloc(allocSize, 0x20, heap));
        if (decompressedBuffer == nullptr && file->dumpHeap != nullptr && file->dumpHeap != heap) {
            sourceArchiveHeap = file->dumpHeap;
            decompressedBuffer = static_cast<u8 *>(EGG::Heap::alloc(allocSize, 0x20, file->dumpHeap));
        }
        archiveHeap = sourceArchiveHeap;
    }

    if (decompressedBuffer == nullptr) {
        RejectArchive(file, path, "decompression allocation failed");
        return;
    }

    if (!DecodeArchive(compressedData, file->compressedArchiveSize, decompressedBuffer, expandSize)) {
        EGG::Heap::free(decompressedBuffer, sourceArchiveHeap);
        RejectArchive(file, path, "invalid Yaz stream");
        return;
    }
    if (!IsValidArchive(decompressedBuffer, expandSize)) {
        EGG::Heap::free(decompressedBuffer, sourceArchiveHeap);
        RejectArchive(file, path, "invalid U8 archive");
        return;
    }

    u32 appliedOverrides = 0;
    u32 patchedNodes = 0;
    u32 missingOverrides = 0;
    u32 finalSize = expandSize;

    u8 *archiveBase = decompressedBuffer;
    if (canApplyOverrides) {
        // `ApplyLooseOverrides()` may swap `archiveBase` to a repacked buffer on another heap.
        ApplyLooseOverrides(archiveBaseLower, archiveBase, finalSize, sourceArchiveHeap, archiveHeap, &appliedOverrides, &patchedNodes, &missingOverrides, compressedData);
    }
    if (archiveBase == nullptr) {
        RejectArchive(file, path, "archive repack failed");
        return;
    }
    if (archiveBase == decompressedBuffer) {
        archiveHeap = sourceArchiveHeap;
    }

    if (file->compressedArchive != nullptr && file->dumpHeap != nullptr) {
        EGG::Heap::free(file->compressedArchive, file->dumpHeap);
    }
    file->compressedArchive = nullptr;
    file->compressedArchiveSize = 0;
    file->dumpHeap = nullptr;

    file->archiveSize = finalSize;
    file->rawArchive = archiveBase;
    file->archiveHeap = archiveHeap;

    OS::DCStoreRange(archiveBase, finalSize);
    file->status = ARCHIVE_STATUS_DECOMPRESSED;
}
kmBranch(0x80519508, SafeDecompress);

// Preloaded archives borrow their input from the holder.
static void LoadPreloadedArchive(ArchiveFile *file, void *data, u32 size, EGG::Heap *heap) {
    file->compressedArchive = data;
    file->compressedArchiveSize = size;
    file->dumpHeap = nullptr;
    SafeDecompress(file, "buffer_data", heap, nullptr);
    MountLoadedArchive(file, heap);
}
kmCall(0x8052aa5c, LoadPreloadedArchive);

static void LoadDumpedArchive(ArchiveFile *file, const ArchiveFile *source, EGG::Heap *heap) {
    if (source->status != ARCHIVE_STATUS_DUMPED) {
        file->status = ARCHIVE_STATUS_NONE;
        return;
    }
    LoadPreloadedArchive(file, source->compressedArchive, source->compressedArchiveSize, heap);
}
kmCall(0x8052ab34, LoadDumpedArchive);

}  // namespace IOOverrides
}  // namespace Pulsar
