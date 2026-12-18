#include <kamek.hpp>
#include <PulsarSystem.hpp>
#include <RetroRewindChannel.hpp>
#include <IO/FSTIndex.hpp>
#include <core/RK/RKSystem.hpp>
#include <core/egg/mem/Heap.hpp>
#include <core/rvl/dvd/dvd.hpp>
#include <core/rvl/OS/OS.hpp>
#include <include/c_stdlib.h>
#include <include/c_string.h>

// DVD library state read by DVDConvertPathToEntryNum.
extern "C" const u32 *DVDFstEntries;
extern "C" const char *DVDFstStrings;
extern "C" u32 DVDCurrentDirectory;
extern "C" s32 DVDLongFileNameSupport;

namespace Pulsar {
namespace FSTIndex {

// Path lookups scan every entry of each directory on the way, and RR's FST has directories with
// thousands of files, so index entries by (parent directory, lowercase name) once instead.
struct Node {
    u32 key;
    u16 entry;
    u16 parent;
};

static const u32 *sEntries = nullptr;
static Node *sNodes = nullptr;
static u32 sNodeCount = 0;
static volatile bool sReady = false;
static bool sAttempted = false;

// Matches the C locale tolower the DVD library applies to ASCII characters.
static inline u8 Lower(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<u8>(c + ('a' - 'A')) : static_cast<u8>(c);
}

static u32 HashName(u32 parent, const char *name, u32 length) {
    u32 hash = 2166136261u ^ (parent * 0x9e3779b9u);
    for (u32 i = 0; i < length; ++i) {
        hash ^= Lower(name[i]);
        hash *= 16777619u;
    }
    return hash;
}

static bool NameEquals(const char *entryName, const char *name, u32 length) {
    for (u32 i = 0; i < length; ++i) {
        if (entryName[i] == '\0' || Lower(entryName[i]) != Lower(name[i]))
            return false;
    }
    return entryName[length] == '\0';
}

static int CompareNodes(const void *left, const void *right) {
    const Node *lhs = static_cast<const Node *>(left);
    const Node *rhs = static_cast<const Node *>(right);
    if (lhs->key != rhs->key)
        return lhs->key < rhs->key ? -1 : 1;
    return static_cast<int>(lhs->entry) - static_cast<int>(rhs->entry);
}

static EGG::Heap *GetIndexHeap(u32 size) {
    // Leave plenty of the persistent heaps for everything else.
    EGG::Heap *candidates[3] = {System::sInstance->heap, RKSystem::mInstance.EGGRootMEM2, RKSystem::mInstance.EGGRootMEM1};
    for (u32 i = 0; i < 3; ++i) {
        if (candidates[i] != nullptr && candidates[i]->getAllocatableSize(4) >= size + 0x40000)
            return candidates[i];
    }
    return nullptr;
}

static void Build() {
    const u32 *entries = DVDFstEntries;
    const char *strings = DVDFstStrings;
    if (entries == nullptr || strings == nullptr || System::sInstance == nullptr)
        return;

    const s32 level = OS::DisableInterrupts();
    const bool claimed = !sAttempted;
    sAttempted = true;
    OS::RestoreInterrupts(level);
    if (!claimed)
        return;
    // The channel serves RR files from its own DVD hooks, so its lookups keep going through them.
    if (IsNewChannel())
        return;

    const u32 count = entries[2];
    if (count < 2 || count > 0x10000)
        return;
    EGG::Heap *heap = GetIndexHeap(sizeof(Node) * (count - 1));
    if (heap == nullptr)
        return;
    Node *nodes = EGG::Heap::alloc<Node>(sizeof(Node) * (count - 1), -4, heap);
    if (nodes == nullptr)
        return;

    const u32 maxDepth = 32;
    u32 dirs[maxDepth];
    u32 ends[maxDepth];
    u32 depth = 0;
    dirs[0] = 0;
    ends[0] = count;
    for (u32 entry = 1; entry < count; ++entry) {
        while (depth > 0 && entry >= ends[depth]) --depth;
        const u32 *fields = entries + entry * 3;
        const char *name = strings + (fields[0] & 0xffffff);
        Node &node = nodes[entry - 1];
        node.key = HashName(dirs[depth], name, strlen(name));
        node.entry = static_cast<u16>(entry);
        node.parent = static_cast<u16>(dirs[depth]);
        if ((fields[0] & 0xff000000) != 0) {
            if (depth + 1 >= maxDepth) {
                EGG::Heap::free(nodes, heap);
                return;
            }
            ++depth;
            dirs[depth] = entry;
            ends[depth] = fields[2];
        }
    }
    qsort(nodes, count - 1, sizeof(Node), CompareNodes);

    sEntries = entries;
    sNodes = nodes;
    sNodeCount = count - 1;
    sReady = true;
}

// First child of dir named name, in FST order; parts followed by a slash only match directories.
static s32 FindChild(u32 dir, const char *name, u32 length, bool needsDirectory) {
    const u32 key = HashName(dir, name, length);
    u32 low = 0;
    u32 high = sNodeCount;
    while (low < high) {
        const u32 mid = low + (high - low) / 2;
        if (sNodes[mid].key < key)
            low = mid + 1;
        else
            high = mid;
    }
    for (; low < sNodeCount && sNodes[low].key == key; ++low) {
        const Node &node = sNodes[low];
        if (node.parent != dir)
            continue;
        const u32 *fields = DVDFstEntries + node.entry * 3;
        if (needsDirectory && (fields[0] & 0xff000000) == 0)
            continue;
        if (NameEquals(DVDFstStrings + (fields[0] & 0xffffff), name, length))
            return node.entry;
    }
    return -1;
}

s32 ConvertPathToEntryNum(const char *path) {
    if (!sReady) {
        Build();
        if (!sReady)
            return DVD::ConvertPathToEntryNum(path);
    }
    // 8.3 name validation, relative components and an FST moved or resized by a reload stay with the original.
    if (DVDLongFileNameSupport == 0 || DVDFstEntries != sEntries || sEntries[2] != sNodeCount + 1)
        return DVD::ConvertPathToEntryNum(path);

    u32 dir = DVDCurrentDirectory;
    const char *cur = path;
    for (;;) {
        const char c = *cur;
        if (c == '\0')
            return dir;
        if (c == '/') {
            dir = 0;
            ++cur;
            continue;
        }
        if (c == '.')
            return DVD::ConvertPathToEntryNum(path);

        const char *end = cur;
        while (*end != '\0' && *end != '/') ++end;
        const bool isLast = *end == '\0';
        const s32 entry = FindChild(dir, cur, static_cast<u32>(end - cur), !isLast);
        if (entry < 0 || isLast)
            return entry;
        dir = static_cast<u32>(entry);
        cur = end + 1;
    }
}
}  // namespace FSTIndex
}  // namespace Pulsar
