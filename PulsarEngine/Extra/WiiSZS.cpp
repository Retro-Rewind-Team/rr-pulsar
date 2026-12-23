#include <kamek.hpp>
#include <Extra/WiiSZS.hpp>
#include <core/rvl/OS/OS.hpp>
#include <core/rvl/OS/OSCache.hpp>
#include <core/rvl/OS/OSthread.hpp>
#include <Dolphin/DolphinIOS.hpp>

namespace Pulsar {
namespace WiiSZS {

// Field order is shared with WiiSZSWindow.S.
struct Window {
    const u8 *src;
    u8 *dst;
    u8 *end;
    u8 *zero;
    const u8 *limit;
};

extern "C" void WiiSZSWindow(Window *window);
extern "C" u32 WiiSZSBusy();
extern "C" void WiiSZSSync();
extern "C" const u32 WiiSZSWindow_mask[];

static const u32 historySize = 4096;
static const u32 pageSize = 1024;
static const u32 overlap = 32;

// Finish complete flag groups so the assembly can resume at a flag byte.
static bool DecodeGroups(Window &w, const u8 *srcEnd, u8 *begin, u8 *stop) {
    while (w.dst < stop) {
        if (w.src == srcEnd)
            return false;
        const u8 flags = *w.src++;
        for (u32 mask = 0x80; mask && w.dst < w.end; mask >>= 1) {
            if (w.src == srcEnd)
                return false;
            if (flags & mask) {
                *w.dst++ = *w.src++;
                continue;
            }

            const u32 high = *w.src++;
            if (w.src == srcEnd)
                return false;
            const u32 distance = ((high & 15) << 8) + *w.src++ + 1;
            u32 length = (high >> 4) + 2;
            if (length == 2) {
                if (w.src == srcEnd)
                    return false;
                length = *w.src++ + 18;
            }
            if (distance > static_cast<u32>(w.dst - begin) || length > static_cast<u32>(w.end - w.dst))
                return false;

            const u8 *match = w.dst - distance;
            while (length--) *w.dst++ = *match++;
        }
    }
    return true;
}

static void Transfer(u8 *slot, const u8 *src) {
    OS::DCStoreRange(const_cast<u8 *>(src), pageSize);
    OS::LCLoadBlocks(slot, src, pageSize / 32);
}

// Keep the locked cache exclusive for short bursts without masking interrupts.
static bool Stream(Window &w, const u8 *srcEnd) {
    const u8 *page = reinterpret_cast<const u8 *>(reinterpret_cast<u32>(w.src) & ~31u);
    u8 *const first = reinterpret_cast<u8 *>(0xe0000020);
    u8 *const second = first + pageSize + overlap;
    u8 *slot = first;
    const u8 *start = w.dst;

    const int previous = OS::DisableScheduler();
    if (WiiSZSBusy()) {
        OS::EnableScheduler();
        return false;
    }

    OS::LCEnable();
    Transfer(slot, page);
    WiiSZSSync();
    const bool ready = *reinterpret_cast<const volatile u32 *>(slot) == *reinterpret_cast<const u32 *>(page);
    if (ready) {
        w.src = slot + (w.src - page);
        for (;;) {
            u8 *next = slot == first ? second : first;
            page += pageSize;
            const bool more = srcEnd - page >= pageSize && w.dst - start < 0x10000;
            if (more)
                Transfer(next, page);
            w.limit = slot + pageSize - overlap;
            WiiSZSWindow(&w);
            const u32 left = slot + pageSize - w.src;
            if (more)
                WiiSZSSync();
            if (!more || left > overlap || w.end - w.dst <= historySize) {
                w.src = page - left;
                break;
            }
            // Carry the last partial group into the next page.
            u32 *prefix = reinterpret_cast<u32 *>(next - overlap);
            for (u32 i = 0; i < overlap / sizeof(u32); ++i) prefix[i] = reinterpret_cast<const u32 *>(w.limit)[i];
            w.src = next - left;
            slot = next;
        }
    }
    OS::LCDisable();
    OS::EnableScheduler();
    if (previous == 0)
        OS::YieldThread();
    return ready;
}

static bool Expand(const u8 *src, const u8 *srcEnd, u8 *dest, u32 size) {
    Window w = {src + 16, dest, dest + size, nullptr, nullptr};
    // WiiCompiled can call this before Pulsar's data is loaded and cannot follow the jump table.
    if (size > 2 * historySize && WiiSZSWindow_mask[0] != 0 && !Dolphin::IsWiiCompiled()) {
        // Once the history is full, all 12-bit distances are valid.
        if (!DecodeGroups(w, srcEnd, dest, dest + historySize))
            return false;

        if (srcEnd && size >= 0x10000 && (reinterpret_cast<u32>(src) & 0xfc00001f) == 0x90000000) {
            while (w.end - w.dst > historySize && srcEnd - w.src >= pageSize) {
                if (!Stream(w, srcEnd))
                    break;
            }
        }

        // A group consumes at most 25 bytes and emits at most 8 * 273 bytes.
        if (w.end - w.dst > historySize && (!srcEnd || srcEnd - w.src > overlap)) {
            w.limit = srcEnd ? srcEnd - overlap : reinterpret_cast<const u8 *>(~0u);
            WiiSZSWindow(&w);
        }
    }
    return DecodeGroups(w, srcEnd, dest, w.end);
}

bool DecodeArchive(const u8 *src, u32 size, u8 *dest, u32 expandedSize) {
    if (!src || !dest || size <= 16 || !expandedSize || expandedSize > 0x7fffffff)
        return false;
    if (reinterpret_cast<const u32 *>(src)[1] != expandedSize)
        return false;
    return Expand(src, src + size, dest, expandedSize);
}

// The game's decodeSZS ABI supplies no compressed length.
u32 Decode(const void *src, void *dest) {
    if (!src || !dest)
        return 0;
    const u32 size = static_cast<const u32 *>(src)[1];
    if (size > 0x7fffffff)
        return 0;
    return Expand(static_cast<const u8 *>(src), nullptr, static_cast<u8 *>(dest), size) ? size : 0;
}

// Original FastSZS hook sites by Rambo.
kmCall(0x80218be8, Decode);
kmCall(0x80519560, Decode);
kmCall(0x8051d350, Decode);
kmCall(0x8051d644, Decode);

}  // namespace WiiSZS
}  // namespace Pulsar
