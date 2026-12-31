#include <kamek.hpp>
#include <Race/Checkpoint3D.hpp>
#include <core/System/SystemManager.hpp>
#include <MarioKartWii/KMP/KMPManager.hpp>
#include <MarioKartWii/Kart/KartLink.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <Race/Gravity/Gravity.hpp>
#include <Race/Gravity/GravityMath.hpp>

// the optional CK3D block follows the per-checkpoint music bytes and 4-byte alignment padding
// u32 magic, u16 version, u16 checkpoint count, then one RawEntry per checkpoint

namespace Pulsar {
namespace Race {
namespace Checkpoint3D {

using namespace Gravity::GMath;

static const u32 BLOCK_MAGIC = 0x434B3344;  // 'CK3D'
static const u16 BLOCK_VERSION = 1;
static const s16 RR_TRAILER_FLAG = 0x5252;
static const u16 MAX_CHECKPOINTS = 256;  // CKPT links are u8, CKPH group links can still reach a 256th
static const u8 NO_PLAYER = 0xFF;

struct RawEntry {
    float leftY;
    float rightY;
    float up[3];
    float heightAbove;
    float heightBelow;
};  // 0x1c

struct Gate {
    Vec3 left;
    Vec3 right;
    Vec3 up;  // unit
    Vec3 normal;  // unit, points towards the next checkpoint
    float above;  // 0 = unlimited
    float below;
    bool valid;
};

static Gate sGates[MAX_CHECKPOINTS];
static const KMP::CKPTSection *sSection = nullptr;  // null = vanilla checkpoints
static u8 sPlayer = NO_PLAYER;  // player findSector is running for
static u32 sKmpSize = 0;
static Vec3 sRealFront;  // the kart front the wrong way check is looking at

void SetKmpSize(u32 size) {
    sKmpSize = size;
}

static bool Active() {
    const KMP::Manager *kmp = KMP::Manager::sInstance;
    return sSection != nullptr && kmp != nullptr && kmp->ckptSection == sSection;
}

static const Gate *GateOf(const KMP::Holder<CKPT> *cp) {
    if (cp == nullptr || cp->id < 0 || cp->id >= sSection->pointCount)
        return nullptr;
    const Gate &g = sGates[cp->id];
    if (!g.valid)
        return nullptr;
    return &g;
}

bool GetGate(u16 checkpointIdx, Vec3 &left, Vec3 &right, Vec3 &up, float &above, float &below) {
    if (!Active() || checkpointIdx >= sSection->pointCount)
        return false;
    const Gate &g = sGates[checkpointIdx];
    if (!g.valid)
        return false;
    left = g.left;
    right = g.right;
    up = g.up;
    above = g.above;
    below = g.below;
    return true;
}

static bool IsFinite(float v) {
    u32 bits;
    memcpy(&bits, &v, sizeof(bits));
    return (bits & 0x7F800000) != 0x7F800000;  // exponent all ones = inf or NaN
}

// the next section or end of file bounds the checkpoint data
static u32 SectionSize(const KMP::Manager &kmp, const u8 *section) {
    const KMP::RawHolder *holder = kmp.rawHolder;
    if (holder == nullptr || holder->offsetToSections == nullptr)
        return 0;
    const KMPHeader &header = holder->rawKMP;
    const u8 *base = reinterpret_cast<const u8 *>(&header);
    if (sKmpSize == 0)
        return 0;
    const u32 fileSize = (header.fileSize < sKmpSize) ? header.fileSize : sKmpSize;
    const u32 sectionAt = static_cast<u32>(section - base);
    const u32 tableAt = static_cast<u32>(reinterpret_cast<const u8 *>(holder->offsetToSections) - base);
    if (sectionAt >= fileSize || header.headerSize > fileSize || tableAt > fileSize || header.sectionCount > (fileSize - tableAt) / sizeof(u32))
        return 0;
    u32 end = fileSize;
    for (u16 i = 0; i < header.sectionCount; ++i) {
        const u32 offset = holder->offsetToSections[i];
        if (offset >= fileSize - header.headerSize)
            continue;
        const u32 other = header.headerSize + offset;
        if (other > sectionAt && other < end)
            end = other;
    }
    return end - sectionAt;
}

static const RawEntry *FindBlock(const KMP::Manager &kmp, const KMP::CKPTSection &section) {
    const KMPBlock<CKPT> *raw = section.rawKMPBlock;
    if (raw == nullptr || raw->header.flag != RR_TRAILER_FLAG)
        return nullptr;
    const u16 count = raw->header.entryCount;
    if (count == 0 || count > MAX_CHECKPOINTS || count != section.pointCount)
        return nullptr;

    const u8 *start = reinterpret_cast<const u8 *>(raw);
    const u32 size = SectionSize(kmp, start);
    u32 offset = sizeof(BlockHeader) + count * sizeof(CKPT) + count;  // + the music bytes
    offset = (offset + 3) & ~3u;
    if (offset + 8 > size)
        return nullptr;
    const u8 *block = start + offset;
    if (*reinterpret_cast<const u32 *>(block) != BLOCK_MAGIC || *reinterpret_cast<const u16 *>(block + 4) != BLOCK_VERSION || *reinterpret_cast<const u16 *>(block + 6) != count)
        return nullptr;
    if (offset + 8 + count * sizeof(RawEntry) > size)
        return nullptr;
    return reinterpret_cast<const RawEntry *>(block + 8);
}

// scale first to avoid overflow or underflow during normalization
static bool NormalizeAnySize(Vec3 &v) {
    if (!IsFinite(v.x) || !IsFinite(v.y) || !IsFinite(v.z))
        return false;
    float big = (v.x < 0.0f) ? -v.x : v.x;
    const float ay = (v.y < 0.0f) ? -v.y : v.y;
    const float az = (v.z < 0.0f) ? -v.z : v.z;
    if (ay > big)
        big = ay;
    if (az > big)
        big = az;
    if (big == 0.0f)
        return false;
    Set(v, v.x / big, v.y / big, v.z / big);
    return Normalize(v);
}

static void MidPoint(Vec3 &out, const Gate &g) {
    Set(out, (g.left.x + g.right.x) * 0.5f, (g.left.y + g.right.y) * 0.5f, (g.left.z + g.right.z) * 0.5f);
}

static void BuildGates(const KMP::CKPTSection &section, const RawEntry *raw) {
    const u16 count = section.pointCount;
    for (u16 i = 0; i < count; ++i) {
        const CKPT &ckpt = *section.holdersArray[i]->raw;
        const RawEntry &e = raw[i];
        Gate &g = sGates[i];
        Set(g.left, ckpt.leftPoint.x, IsFinite(e.leftY) ? e.leftY : 0.0f, ckpt.leftPoint.z);
        Set(g.right, ckpt.rightPoint.x, IsFinite(e.rightY) ? e.rightY : 0.0f, ckpt.rightPoint.z);
        Set(g.up, e.up[0], e.up[1], e.up[2]);
        if (!NormalizeAnySize(g.up))
            Set(g.up, 0.0f, 1.0f, 0.0f);
        // NaN and inf count as unlimited (inf would turn the interpolated limit into NaN).
        g.above = (IsFinite(e.heightAbove) && e.heightAbove > 0.0f) ? e.heightAbove : 0.0f;
        g.below = (IsFinite(e.heightBelow) && e.heightBelow > 0.0f) ? e.heightBelow : 0.0f;

        // cross(up, right - left) is vanilla's checkpoint direction when up is +Y.
        Vec3 across;
        Sub(across, g.right, g.left);
        Cross(g.normal, g.up, across);
        g.valid = Normalize(g.normal);
        if (!g.valid) {
            // up runs along the line, so there's no plane. Stand the gate up straight instead.
            Set(g.up, 0.0f, 1.0f, 0.0f);
            Cross(g.normal, g.up, across);
            g.valid = Normalize(g.normal);
        }
    }

    // use checkpoint order to resolve reversed endpoints on inverted roads
    for (u16 i = 0; i < count; ++i) {
        Gate &g = sGates[i];
        if (!g.valid)
            continue;
        const KMP::Holder<CKPT> &holder = *section.holdersArray[i];
        Vec3 from, to;
        bool haveDir = false;
        if (holder.nextCKPTCount > 0 && holder.next[0].holder != nullptr && holder.next[0].holder->id >= 0 && holder.next[0].holder->id < count) {
            MidPoint(from, g);
            MidPoint(to, sGates[holder.next[0].holder->id]);
            haveDir = true;
        } else if (holder.prevCKPTCount > 0 && holder.prevHolders[0] != nullptr && holder.prevHolders[0]->id >= 0 && holder.prevHolders[0]->id < count) {
            MidPoint(from, sGates[holder.prevHolders[0]->id]);
            MidPoint(to, g);
            haveDir = true;
        }
        if (!haveDir)
            continue;
        Vec3 dir;
        Sub(dir, to, from);
        if (Dot(dir, g.normal) < 0.0f) {
            const Vec3 left = g.left;
            g.left = g.right;
            g.right = left;
            Set(g.normal, -g.normal.x, -g.normal.y, -g.normal.z);
        }
    }
}

static void FixDistances(KMP::CKPTSection &section) {
    const u16 count = section.pointCount;
    for (u16 i = 0; i < count; ++i) {
        KMP::Holder<CKPT> &holder = *section.holdersArray[i];
        Vec3 from;
        MidPoint(from, sGates[i]);
        for (u16 k = 0; k < holder.nextCKPTCount && k < 6; ++k) {
            const KMP::Holder<CKPT> *next = holder.next[k].holder;
            if (next == nullptr || next->id < 0 || next->id >= count)
                continue;
            Vec3 to, d;
            MidPoint(to, sGates[next->id]);
            Sub(d, to, from);
            holder.next[k].distance = EGG::Math::Sqrt(LengthSq(d));
        }
    }
    section.totalDistance = section.CalcTotalDistance();
}

// reset the gate cache whenever a course loads
static KMP::CKPTSection *ParseCheckpoints(const KMP::Manager *kmp, u32 magic) {
    sSection = nullptr;
    KMP::CKPTSection *section = kmp->ParseCKPT(magic);
    if (section == nullptr || section->pointCount == 0 || section->holdersArray == nullptr)
        return section;
    const RawEntry *raw = FindBlock(*kmp, *section);
    if (raw == nullptr)
        return section;
    BuildGates(*section, raw);
    FixDistances(*section);
    sSection = section;
    return section;
}
kmCall(0x805128bc, ParseCheckpoints);

static void Lerp(Vec3 &out, const Vec3 &a, const Vec3 &b, float t) {
    Set(out, a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}

// each gate controls the height limit on its half of the link
static float BandLimit(float a, float b, float t) {
    if (a > 0.0f && b > 0.0f)
        return a * (1.0f - t) + b * t;  // keeps each end exact, even for wildly different caps
    if (t < 0.5f)
        return (a > 0.0f) ? a : 0.0f;
    return (b > 0.0f) ? b : 0.0f;
}

// use the interpolated up for the side wall so it banks with the road
static bool InsideSide(const Vec3 &edge0, const Vec3 &edge1, const Vec3 &up, const Vec3 &pos, bool leftEdge) {
    Vec3 e, n, d;
    Sub(e, edge1, edge0);
    Cross(n, e, up);
    Sub(d, pos, edge0);
    const float side = Dot(n, d);
    return leftEdge ? side >= 0.0f : side <= 0.0f;
}

// only the sign of the distance to the interpolated cross section matters
static float SectionSide(const Gate &a, const Gate &b, const Vec3 &pos, float t) {
    Vec3 left, right, across, up, n, d;
    Lerp(left, a.left, b.left, t);
    Lerp(right, a.right, b.right, t);
    Lerp(up, a.up, b.up, t);
    Sub(across, right, left);
    Cross(n, across, up);
    Lerp(d, left, right, 0.5f);
    Sub(d, pos, d);
    return Dot(d, n);
}

static void UpAt(Vec3 &up, const Gate &a, const Gate &b, float t) {
    Lerp(up, a.up, b.up, t);
    if (!Normalize(up))
        up = a.up;
}

// project onto the road line perpendicular to up before measuring height
static float HeightAt(const Gate &a, const Gate &b, float t, const Vec3 &up, const Vec3 &pos, float *distSq = nullptr) {
    Vec3 d;
    Vec3 left, right, across;
    Lerp(left, a.left, b.left, t);
    Lerp(right, a.right, b.right, t);
    Sub(across, right, left);
    Sub(d, pos, left);
    Vec3 acrossFlat = across;
    Vec3 dFlat = d;
    Flatten(acrossFlat, up);
    Flatten(dFlat, up);
    const float len = LengthSq(acrossFlat);
    float s = (len > 0.0f) ? Dot(dFlat, acrossFlat) / len : 0.5f;
    if (s < 0.0f)
        s = 0.0f;
    if (s > 1.0f)
        s = 1.0f;
    AddScaled(left, across, s);
    Sub(d, pos, left);
    if (distSq != nullptr)
        *distSq = LengthSq(d);
    return Dot(d, up);
}

static float Bisect(const Gate &a, const Gate &b, const Vec3 &pos, float lo, float hi, bool loNegative) {
    for (int i = 0; i < 16; ++i) {
        const float mid = (lo + hi) * 0.5f;
        const float side = SectionSide(a, b, pos, mid);
        if (side == 0.0f)
            return mid;  // exactly on it
        if ((side < 0.0f) == loNegative)
            lo = mid;
        else
            hi = mid;
    }
    return (lo + hi) * 0.5f;
}

// a twisting link can have several cross sections through the same position
// split the cubic at its turning points and choose the root nearest the road
static float RoadSpot(const Gate &a, const Gate &b, const Vec3 &pos, float tEnd, Vec3 &up, float &height) {
    // reconstruct the cubic in newton form from four equally spaced samples
    const float f0 = SectionSide(a, b, pos, 0.0f);
    const float f1 = SectionSide(a, b, pos, 1.0f / 3.0f);
    const float f2 = SectionSide(a, b, pos, 2.0f / 3.0f);
    const float f3 = SectionSide(a, b, pos, 1.0f);
    const float d1 = f1 - f0;
    const float d2 = f2 - 2.0f * f1 + f0;
    const float d3 = f3 - 3.0f * f2 + 3.0f * f1 - f0;
    const float c3 = d3 / 6.0f;
    const float c2 = d2 * 0.5f - d3 * 0.5f;
    const float c1 = d1 - d2 * 0.5f + d3 / 3.0f;

    float cuts[4];
    int cutCount = 0;
    cuts[cutCount++] = 0.0f;
    const float qa = 3.0f * c3;
    const float qb = 2.0f * c2;
    float turns[2];
    int turnCount = 0;
    if (qa != 0.0f) {
        const float disc = qb * qb - 4.0f * qa * c1;
        if (disc >= 0.0f) {
            const float root = EGG::Math::Sqrt(disc);
            turns[turnCount++] = (-qb - root) / (2.0f * qa) / 3.0f;
            turns[turnCount++] = (-qb + root) / (2.0f * qa) / 3.0f;
            if (turns[0] > turns[1]) {
                const float swap = turns[0];
                turns[0] = turns[1];
                turns[1] = swap;
            }
        }
    } else if (qb != 0.0f) {
        turns[turnCount++] = -c1 / qb / 3.0f;
    }
    for (int i = 0; i < turnCount; ++i) {
        if (turns[i] > 0.0f && turns[i] < 1.0f)
            cuts[cutCount++] = turns[i];
    }
    cuts[cutCount++] = 1.0f;

    float best = -1.0f;
    float bestHeight = 0.0f;
    float bestDistSq = 0.0f;
    for (int i = 0; i + 1 < cutCount; ++i) {
        const float lo = cuts[i];
        const float hi = cuts[i + 1];
        const float sideLo = SectionSide(a, b, pos, lo);
        const float sideHi = SectionSide(a, b, pos, hi);
        float roots[2];
        int rootCount = 0;
        if (sideLo == 0.0f)
            roots[rootCount++] = lo;
        if (sideHi == 0.0f)
            roots[rootCount++] = hi;
        if (rootCount == 0 && (sideLo < 0.0f) != (sideHi < 0.0f))
            roots[rootCount++] = Bisect(a, b, pos, lo, hi, sideLo < 0.0f);
        for (int r = 0; r < rootCount; ++r) {
            Vec3 rootUp;
            UpAt(rootUp, a, b, roots[r]);
            float distSq;
            const float h = HeightAt(a, b, roots[r], rootUp, pos, &distSq);
            if (best < 0.0f || distSq < bestDistSq) {
                bestDistSq = distSq;
                best = roots[r];
                bestHeight = h;
            }
        }
    }
    if (best < 0.0f) {
        best = tEnd;
        UpAt(up, a, b, best);
        height = HeightAt(a, b, best, up, pos);
        return best;
    }
    UpAt(up, a, b, best);
    height = bestHeight;
    return best;
}

static bool InsideBand(const Gate &a, const Gate &b, float t, float height) {
    const float above = BandLimit(a.above, b.above, t);
    const float below = BandLimit(a.below, b.below, t);
    if (above > 0.0f && height > above)
        return false;
    if (below > 0.0f && height < -below)
        return false;
    return true;
}

// compare against the interpolated up so overlapping roads can face opposite ways
static bool UpMatchesGravity(const Vec3 &up) {
    if (sPlayer >= Gravity::MAX_PLAYERS)
        return true;
    return Dot(up, Gravity::GetKartGravity(sPlayer).up) >= 0.0f;
}

// return 0 inside, 1 outside or 2 between the sides but beyond an end
static u32 CheckSector(KMP::Holder<CKPT> *cp, const Vec3 &pos, float &ratio) {
    if (!Active())
        return cp->CalcCompletion(pos, ratio);
    const Gate *g = GateOf(cp);
    bool between = false;
    for (u16 k = 0; g != nullptr && k < cp->nextCKPTCount && k < 6; ++k) {
        const Gate *h = GateOf(cp->next[k].holder);
        if (h == nullptr)
            continue;

        Vec3 d;
        Sub(d, pos, g->left);
        const float d0 = Dot(d, g->normal);
        Sub(d, pos, h->left);
        const float d1 = Dot(d, h->normal);
        // Equal distances to both gates: no ratio, but the sign still says before or after.
        const float denom = d0 - d1;
        float t = (denom != 0.0f) ? d0 / denom : (d0 < 0.0f) ? -1.0f : (d0 > 0.0f) ? 2.0f : 0.0f;
        // Behind both gates (or past both) the quotient can still come out on the wrong side
        // when the gates lean differently, and findSector searches the way it points.
        if (d0 < 0.0f && d1 < 0.0f && t >= 0.0f)
            t = -1.0f;
        if (d0 > 0.0f && d1 > 0.0f && t <= 1.0f)
            t = 2.0f;
        // Behind the first gate and in front of the second gives a ratio in range too.
        if (t >= 0.0f && t <= 1.0f && (d0 < 0.0f || d1 > 0.0f))
            continue;

        // The side walls use the up at the kart's progress through the quad (the documented rule),
        // the height band and the gravity check the road's up at the kart's spot on the road.
        const float tUp = (t < 0.0f) ? 0.0f : (t > 1.0f) ? 1.0f : t;
        Vec3 up;
        Lerp(up, g->up, h->up, tUp);
        if (!Normalize(up))
            up = g->up;
        if (!InsideSide(g->left, h->left, up, pos, true) || !InsideSide(g->right, h->right, up, pos, false))
            continue;
        Vec3 roadUp;
        float height;
        const float tRoad = RoadSpot(*g, *h, pos, tUp, roadUp, height);
        if (!InsideBand(*g, *h, tRoad, height) || !UpMatchesGravity(roadUp))
            continue;

        ratio = t;
        if (t >= 0.0f && t <= 1.0f)
            return 0;
        between = true;
    }
    return between ? 2 : 1;
}
kmCall(0x80511190, CheckSector);  // findRecursiveSector
kmCall(0x8051158c, CheckSector);  // findSector, current checkpoint
kmCall(0x80511d9c, CheckSector);  // findSector, remote players' search over every checkpoint

static s16 FindSector(KMP::Manager *kmp, u8 playerId, const Vec3 &pos, u32 curCP, float &completion, bool isRemote) {
    sPlayer = playerId;
    const s16 ret = kmp->CalcNextCP(playerId, pos, curCP, completion, isRemote);
    sPlayer = NO_PLAYER;
    return ret;
}
kmCall(0x8053547c, FindSector);  // RaceinfoPlayer::Update
// skip the gravity check on the starting grid until the first kart update

// use the gate normal and full kart direction on vertical or inverted roads
static float WrongWayDot(const KMP::Holder<CKPT> *cp, float a, float b) {
    if (!Active())
        return b + a;
    const Gate *g = GateOf(cp);
    Vec3 f = sRealFront;  // the 3D front WrongWayFront saw, before any nudge
    if (g == nullptr || !Normalize(f))
        return b + a;
    return Dot(f, g->normal);
}

// keep the wrong-way check active even when the kart points straight up or down
static void WrongWayFront(const Kart::Link *link, Vec3 &front) {
    link->GetBodyMatCol2(front);
    sRealFront = front;
    if (Active() && front.x == 0.0f && front.z == 0.0f)
        front.x = 1.0e-6f;
}
kmCall(0x805355d4, WrongWayFront);

// r31 holds the checkpoint. preserve the threshold in f0
static asmFunc WrongWayThunk() {
    ASM(
        nofralloc;
        stwu r1, -0x20(r1);
        mflr r0;
        stw r0, 0x24(r1);
        stfs f0, 0x10(r1);
        mr r3, r31;
        bl WrongWayDot;
        lfs f0, 0x10(r1);
        lwz r0, 0x24(r1);
        mtlr r0;
        addi r1, r1, 0x20;
        blr;)
}
kmCall(0x8053564c, WrongWayThunk);

// use the original millisecond steps against the gate plane
static u32 FinishTime(KMP::Manager *kmp, u16 cpIdx, const Vec3 &pos, const Vec3 &prevPos) {
    if (!Active() || cpIdx >= sSection->pointCount || !sGates[cpIdx].valid)
        return kmp->CalcExactFinishTime(cpIdx, pos, prevPos);
    const Gate &g = sGates[cpIdx];
    const float frame = SystemManager::sInstance->frameDuration;
    Vec3 d;
    Sub(d, pos, prevPos);
    const float step = Dot(d, g.normal) * (1.0f / frame);
    Sub(d, prevPos, g.left);
    float dist = Dot(d, g.normal) + step;
    u32 ms = 1;
    while (static_cast<float>(ms) < frame && dist < 0.0f) {
        dist += step;
        ++ms;
    }
    return ms;
}
kmCall(0x80534a60, FinishTime);  // RaceinfoPlayer::EndLap

}  // namespace Checkpoint3D
}  // namespace Race
}  // namespace Pulsar
