#ifndef _PUL_RACEPACER_
#define _PUL_RACEPACER_
#include <types.hpp>

namespace Pulsar {
namespace Network {

// Decides which aids get a RACE packet on a pass of the network loop, how many a link can take and how many we want back.
// Has no game dependencies so it can be tested on a PC. Rates are packets per second, times are milliseconds.

static const float PACER_STOCK_RATE = 30.0f;  // to all peers together, also the lowest budget
static const float PACER_PAIR_MAX = 30.0f;
static const float PACER_PAIR_START = 15.0f;
static const float PACER_PAIR_SILENT = 8.0f;  // before the first trailer
static const float PACER_PAIR_BASE = 2.0f;  // everyone gets this, the rest goes to the nearest karts
static const float PACER_MIN_WEIGHT = 0.05f;
static const float PACER_RECEIVE_RATIO = 1.5f;  // what we accept, compared to what we send
static const float PACER_MAX_CREDIT = 1.5f;
static const float PACER_URGENT_CAP = 8.0f;  // slower links never send early
static const u32 PACER_HOST_GAP = 500;  // goes first after this, a host link times out after 7s
static const u32 PACER_PEER_GAP = 600;
static const u32 PACER_MAX_STEP = 100;

static const u32 LINK_EPOCH = 500;
static const u32 LINK_HOLD = 1000;
static const u32 LINK_STALE = 2000;  // without a trailer
static const u32 LINK_MIN_BLOCK = 5000;
static const float LINK_MAX_DELAY = 50.0f;  // queued in front of the peer
static const float LINK_MIN_ECHO_DELAY = 25.0f;
static const float LINK_MAX_LOSS = 0.4f;
static const float LINK_LOSS_FLOOR = 4.0f;  // stock shares, loss alone never cuts below this
static const float LINK_CUT = 0.7f;
static const float LINK_ADD = 2.0f;  // per epoch
static const float LINK_RESTORE = 0.5f;

static const float LOAD_LONG_PASS = 0.25f;  // share of the passes in an epoch
static const u32 LOAD_LONG_PASS_TIME = 42;  // 2.5 retraces
static const float LOAD_CUT = 0.8f;
static const u32 LOAD_HOLD = 2000;
static const float LOAD_ADD = 0.05f;  // of the maximum budget, per epoch

enum {
    TRAILER_HAS_ECHO = 1
};

// After the last section of a RACE packet
struct RaceTrailer {
    u16 magic;
    u16 sequence;
    u16 stamp;  // ms
    u16 echo;  // the last stamp received from this peer, plus the time since then
    u8 flags;
    u8 grant;  // packets per second it may send us, times 4
    u8 loss;  // percent, of its packets
    u8 delay;  // ms / 2, how long its packets are queued
};

// Smallest of a value that wraps, over the last 5 to 10 seconds
class RecentMinimum {
public:
    void Reset() {
        this->hasValue = false;
    }
    float GetExcess(u16 value, u32 now) {
        if (!this->hasValue) {
            this->hasValue = true;
            this->current = value;
            this->previous = value;
            this->start = now;
        } else if (now - this->start > LINK_MIN_BLOCK) {
            this->previous = this->current;
            this->current = value;
            this->start = now;
        }
        if (static_cast<s16>(value - this->current) < 0)
            this->current = value;
        const s16 low = static_cast<s16>(this->current - this->previous) < 0 ? static_cast<s16>(value - this->current) : static_cast<s16>(value - this->previous);
        return low > 0 ? static_cast<float>(low) : 0.0f;
    }

private:
    u32 start;
    u16 current;
    u16 previous;
    bool hasValue;
};

class RaceLatency {
public:
    void Reset() {
        this->snapshot = 0;
        this->lastEcho = 0;
        this->older = 0;
        this->previous = 0;
        this->roundTrip = 0.0f;
    }

    void Add(u16 rtt, u32 now) {
        if (rtt == 0 || rtt > 1000)
            return;
        if (this->previous && now - this->lastEcho > LINK_STALE)
            this->Reset();
        if (this->older) {
            // Median of three, then follow queues on the same timescale as the kart's delay average.
            const u16 low = this->older < this->previous ? this->older : this->previous;
            const u16 high = this->older > this->previous ? this->older : this->previous;
            const float sample = static_cast<float>(rtt < low ? low : (rtt > high ? high : rtt));
            const float elapsed = static_cast<float>(now - this->lastEcho);
            if (this->roundTrip == 0.0f)
                this->roundTrip = sample;
            else
                this->roundTrip += elapsed / (1000.0f + elapsed) * (sample - this->roundTrip);
            // Pack the 22-bit timestamp and 10-bit round trip (ms) into one word.
            this->snapshot = (now << 10) | static_cast<u32>(this->roundTrip + 0.5f);
        }
        this->older = this->previous;
        this->previous = rtt;
        this->lastEcho = now;
    }

    u32 GetSnapshot(u32 now) const {
        return this->snapshot && now - this->lastEcho <= LINK_STALE ? this->snapshot : 0;
    }

    static float Read(u32 snapshot, u32 now) {
        const u32 age = (now - (snapshot >> 10)) & 0x3FFFFF;
        return age <= LINK_STALE ? 0.5f * static_cast<float>(snapshot & 0x3FF) : 0.0f;
    }

private:
    u32 snapshot;
    u32 lastEcho;
    u16 older;
    u16 previous;
    float roundTrip;
};

struct RaceLinkState {
    void Reset(u32 now) {
        this->cap = PACER_PAIR_SILENT;
        this->savedCap = 0.0f;
        this->grant = PACER_PAIR_MAX;
        this->loss = 0.0f;
        this->delay = 0.0f;
        this->echoDelay = 0.0f;
        this->remoteLoss = 0.0f;
        this->remoteDelay = 0.0f;
        this->lastTrailer = now;
        this->lossStart = now;
        this->holdEnd = now;
        this->oneWay.Reset();
        this->roundTrip.Reset();
        this->latency.Reset();
        this->expected = 0;
        this->received = 0;
        this->remoteSequence = 0;
        this->remoteStamp = 0;
        this->hasTrailer = false;
    }

    // Trailers older than the last one are not passed on
    void OnTrailer(const RaceTrailer &trailer, u32 now) {
        if (!this->hasTrailer) {
            this->hasTrailer = true;
            this->cap = PACER_PAIR_START;
            this->remoteSequence = trailer.sequence - 1;
        } else if (now - this->lastTrailer > 1000 || static_cast<u16>(trailer.sequence - this->remoteSequence) > 0x100) {
            // An outage or a restart isn't a lossy link
            this->remoteSequence = trailer.sequence - 1;
            this->expected = 0;
            this->received = 0;
            this->lossStart = now;
            this->latency.Reset();
        }
        this->expected += static_cast<u16>(trailer.sequence - this->remoteSequence);
        ++this->received;
        this->remoteSequence = trailer.sequence;
        this->remoteStamp = trailer.stamp;
        this->lastTrailer = now;

        this->delay += 0.3f * (this->oneWay.GetExcess(static_cast<u16>(now - trailer.stamp), now) - this->delay);
        if (trailer.flags & TRAILER_HAS_ECHO) {
            const u16 rtt = static_cast<u16>(now - trailer.echo);
            this->echoDelay += 0.3f * (this->roundTrip.GetExcess(rtt, now) - this->echoDelay);
            this->latency.Add(rtt, now);
        }
        this->grant = static_cast<float>(trailer.grant) * 0.25f;
        this->remoteLoss = static_cast<float>(trailer.loss) * 0.01f;
        this->remoteDelay = static_cast<float>(trailer.delay) * 2.0f;
    }

    void Update(u32 now, float stockShare) {
        if (this->expected >= 8 || (this->expected >= 3 && now - this->lossStart > 1500)) {
            const float lost = 1.0f - static_cast<float>(this->received) / static_cast<float>(this->expected);
            this->loss += 0.6f * ((lost > 0.0f ? lost : 0.0f) - this->loss);
            this->expected = 0;
            this->received = 0;
            this->lossStart = now;
        }

        if (now - this->lastTrailer > LINK_STALE) {
            // Nothing comes back, our packets may not arrive either
            if (this->savedCap == 0.0f)
                this->savedCap = this->cap;
            this->Cut(stockShare);
            return;
        }
        if (this->savedCap > 0.0f) {
            if (this->cap < this->savedCap * LINK_RESTORE)
                this->cap = this->savedCap * LINK_RESTORE;
            this->savedCap = 0.0f;
            this->holdEnd = now + LINK_EPOCH;
        }
        if (!this->hasTrailer)
            return;

        // The echo only uses our own clock, a peer that runs too slow looks like a queue otherwise
        const bool isQueued = this->remoteDelay > LINK_MAX_DELAY && this->echoDelay > LINK_MIN_ECHO_DELAY;
        const bool isHeld = static_cast<s32>(now - this->holdEnd) < 0;
        if (isQueued || this->remoteLoss > LINK_MAX_LOSS) {
            if (isHeld)
                return;
            this->Cut(isQueued ? stockShare : LINK_LOSS_FLOOR * stockShare);
            this->holdEnd = now + LINK_HOLD;
        } else if (!isHeld) {
            const float maximum = stockShare > PACER_PAIR_MAX ? stockShare : PACER_PAIR_MAX;
            this->cap += LINK_ADD;
            if (this->cap > maximum)
                this->cap = maximum;
        }
    }

    void Cut(float minimum) {
        if (this->cap <= minimum)
            return;
        this->cap *= LINK_CUT;
        if (this->cap < minimum)
            this->cap = minimum;
    }

    float cap;
    float savedCap;  // before the peer went silent
    float grant;
    float loss;  // of what the peer sends us
    float delay;
    float echoDelay;
    float remoteLoss;  // of what we send
    float remoteDelay;
    u32 lastTrailer;
    u32 lossStart;
    u32 holdEnd;
    RecentMinimum oneWay;
    RecentMinimum roundTrip;
    RaceLatency latency;
    u16 expected;
    u16 received;
    u16 remoteSequence;
    u16 remoteStamp;
    bool hasTrailer;
};

class RacePacer {
public:
    void Reset(float startBudget, float maxBudget, u32 now) {
        this->maxBudget = maxBudget;
        this->budget = startBudget;
        this->peers = 0;
        this->hostLinks = 0;
        this->peerCount = 0;
        this->urgent = 0;
        this->passes = 0;
        this->longPasses = 0;
        this->isOverloaded = false;
        this->lastPass = now;
        this->epochStart = now;
        this->holdEnd = now;
        for (u32 aid = 0; aid < 12; ++aid) {
            this->links[aid].Reset(now);
            this->credit[aid] = static_cast<float>(aid) / 12.0f;
            this->lastSend[aid] = now;
            this->receiveRates[aid] = 0.0f;
        }
    }

    void OnTrailer(u32 aid, const RaceTrailer &trailer, u32 now) {
        this->links[aid].OnTrailer(trailer, now);
    }

    void SetOverloaded() {
        this->isOverloaded = true;
    }

    // Something happened to the local player, nearby peers get their next packet early and pay for it afterwards
    void SetUrgent(const float *weights) {
        for (u32 aid = 0; aid < 12; ++aid) {
            if (weights[aid] >= 0.3f)
                this->urgent |= 1 << aid;
        }
    }

    // Once per pass, hostLinks are the peers that can time out
    void Advance(u32 now, u32 peers, u32 hostLinks, const float *weights) {
        this->SetPeers(peers, hostLinks, now);
        const u32 step = now - this->lastPass;
        this->lastPass = now;
        ++this->passes;
        if (step > LOAD_LONG_PASS_TIME)
            ++this->longPasses;
        if (this->peerCount == 0)
            return;
        if (now - this->epochStart >= LINK_EPOCH)
            this->UpdateEpoch(now);

        float rates[12];
        this->ShareBudget(rates, this->budget, weights);
        this->ShareBudget(this->receiveRates, this->budget * PACER_RECEIVE_RATIO, weights);
        const float seconds = static_cast<float>(step < PACER_MAX_STEP ? step : PACER_MAX_STEP) * 0.001f;
        for (u32 aid = 0; aid < 12; ++aid) {
            if (!(this->peers & (1 << aid)))
                continue;
            const RaceLinkState &link = this->links[aid];
            float rate = rates[aid];
            const float stockShare = this->GetStockShare();
            const float grant = link.grant > stockShare ? link.grant : stockShare;
            if (rate > grant)
                rate = grant;
            const float cap = link.cap > stockShare ? link.cap : stockShare;
            if (rate > cap)
                rate = cap;
            this->credit[aid] += rate * seconds;
            if (this->credit[aid] > PACER_MAX_CREDIT)
                this->credit[aid] = PACER_MAX_CREDIT;
        }
    }

    // An aid is tried at most once per call. Empty packets cost nothing, failed sends are charged like good ones.
    template <class Link>
    u32 Send(Link &link, u32 now) {
        const u32 maxSends = this->budget > 60.0f ? 3 : 2;
        u32 candidates = this->peers;
        u32 sends = 0;
        while (sends < maxSends) {
            const s32 aid = this->Pick(candidates, now);
            if (aid < 0)
                break;
            candidates &= ~(1 << aid);
            if (link.IsEmpty(aid))
                continue;
            RaceTrailer trailer;
            this->WriteTrailer(trailer, aid, now);
            link.Send(aid, trailer);
            ++sends;
            this->urgent &= ~(1 << aid);
            this->credit[aid] -= 1.0f;
            if (this->credit[aid] < -1.0f)
                this->credit[aid] = -1.0f;
            this->lastSend[aid] = now;
        }
        return sends;
    }

    float GetBudget() const {
        return this->budget;
    }
    const RaceLinkState &GetLink(u32 aid) const {
        return this->links[aid];
    }

private:
    float GetStockShare() const {
        return PACER_STOCK_RATE / static_cast<float>(this->peerCount);
    }

    void SetPeers(u32 peers, u32 hostLinks, u32 now) {
        const u32 added = peers & ~this->peers;
        this->peers = peers;
        this->hostLinks = hostLinks & peers;
        this->urgent &= peers;
        this->peerCount = 0;
        for (u32 aid = 0; aid < 12; ++aid) {
            if (added & (1 << aid)) {
                this->links[aid].Reset(now);
                this->lastSend[aid] = now;
            }
            if (peers & (1 << aid))
                ++this->peerCount;
        }
    }

    void UpdateEpoch(u32 now) {
        this->epochStart = now;
        for (u32 aid = 0; aid < 12; ++aid) {
            if (this->peers & (1 << aid))
                this->links[aid].Update(now, this->GetStockShare());
        }

        if (this->isOverloaded || static_cast<float>(this->longPasses) > LOAD_LONG_PASS * static_cast<float>(this->passes)) {
            this->budget *= LOAD_CUT;
            if (this->budget < PACER_STOCK_RATE)
                this->budget = PACER_STOCK_RATE;
            this->holdEnd = now + LOAD_HOLD;
        } else if (static_cast<s32>(now - this->holdEnd) >= 0) {
            this->budget += this->maxBudget * LOAD_ADD;
            if (this->budget > this->maxBudget)
                this->budget = this->maxBudget;
        }
        this->isOverloaded = false;
        this->passes = 0;
        this->longPasses = 0;
    }

    void ShareBudget(float *rates, float total, const float *weights) const {
        const float stockShare = this->GetStockShare();
        const float maximum = stockShare > PACER_PAIR_MAX ? stockShare : PACER_PAIR_MAX;
        const float base = stockShare < PACER_PAIR_BASE ? stockShare : PACER_PAIR_BASE;
        float spare = total - base * static_cast<float>(this->peerCount);
        for (u32 aid = 0; aid < 12; ++aid) rates[aid] = base;

        // What a peer at the maximum can't use goes to the others
        u32 open = this->peers;
        for (u32 pass = 0; pass < 3 && open != 0 && spare > 0.01f; ++pass) {
            float sum = 0.0f;
            for (u32 aid = 0; aid < 12; ++aid) {
                if (open & (1 << aid))
                    sum += weights[aid];
            }
            if (!(sum > 0.0f))
                return;
            const float unit = spare / sum;
            for (u32 aid = 0; aid < 12; ++aid) {
                if (!(open & (1 << aid)))
                    continue;
                float extra = unit * weights[aid];
                const float room = maximum - rates[aid];
                if (extra >= room) {
                    extra = room;
                    open &= ~(1 << aid);
                }
                rates[aid] += extra;
                spare -= extra;
            }
        }
    }

    s32 PickOldest(u32 candidates, u32 now, u32 gap) const {
        s32 best = -1;
        for (s32 aid = 0; aid < 12; ++aid) {
            const u32 age = now - this->lastSend[aid];
            if ((candidates & (1 << aid)) && age >= gap) {
                gap = age + 1;
                best = aid;
            }
        }
        return best;
    }

    s32 Pick(u32 candidates, u32 now) const {
        s32 best = this->PickOldest(candidates & this->hostLinks, now, PACER_HOST_GAP);
        if (best < 0 || now - this->lastSend[best] < PACER_PEER_GAP) {
            const s32 peer = this->PickOldest(candidates, now, PACER_PEER_GAP);
            if (peer >= 0)
                best = peer;
        }
        if (best >= 0)
            return best;

        float highest = 1.0f;
        for (s32 aid = 0; aid < 12; ++aid) {
            if (!(candidates & (1 << aid)))
                continue;
            float value = this->credit[aid];
            if ((this->urgent & (1 << aid)) && value > 0.0f && this->links[aid].cap >= PACER_URGENT_CAP)
                value += 1.0f;
            if (value >= highest) {
                highest = value;
                best = aid;
            }
        }
        return best;
    }

    void WriteTrailer(RaceTrailer &trailer, u32 aid, u32 now) {
        const RaceLinkState &link = this->links[aid];
        trailer.magic = 0;
        trailer.sequence = ++this->sequences[aid];
        trailer.stamp = static_cast<u16>(now);
        trailer.echo = static_cast<u16>(link.remoteStamp + (now - link.lastTrailer));
        trailer.flags = link.hasTrailer ? TRAILER_HAS_ECHO : 0;
        trailer.grant = ToByte(this->receiveRates[aid] * 4.0f);
        trailer.loss = ToByte(link.loss * 100.0f);
        trailer.delay = ToByte(link.delay * 0.5f);
    }

    static u8 ToByte(float value) {
        return static_cast<u8>(value >= 255.0f ? 255 : static_cast<s32>(value + 0.5f));
    }

    RaceLinkState links[12];
    float credit[12];
    float receiveRates[12];
    u32 lastSend[12];
    u16 sequences[12];  // go on across races, receivers drop old ones
    float budget;  // to all peers together
    float maxBudget;
    u32 peers;
    u32 hostLinks;
    u32 peerCount;
    u32 urgent;
    u32 passes;
    u32 longPasses;
    u32 lastPass;
    u32 epochStart;
    u32 holdEnd;
    bool isOverloaded;
};

}  // namespace Network
}  // namespace Pulsar

#endif
