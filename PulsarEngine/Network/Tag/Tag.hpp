#ifndef _PULSAR_TAG_
#define _PULSAR_TAG_

#include <IO/RRTag.hpp>

class LayoutUIControl;
namespace Pulsar {
struct ConfigFile;
namespace Tag {

enum Rule {
    CHARACTER_RACES,
    TROPHIES,
    VR,
    CUSTOM_RACES,
    SLOT_RACES,
    CHARACTER_WINS,
    TOTAL_RACES,
    TOTAL_WINS,
    PODIUMS,
    BR,
    CT_TROPHIES,
    RANKING_BADGE
};

struct Definition {
    u32 id;
    u32 threshold;
    u32 color;
    u8 rule;
    u8 character;
    u8 slot;
    u8 padding;
    wchar_t text[32];
};
static_assert(sizeof(Definition) == 80, "Tag config record");

struct Section {
    u32 magic;
    u32 count;
    Definition tags[1];
};

struct UnlockQueue {
    u32 pid;
    u8 indices[RRTag::capacity];
    u8 size;
    u8 saved;

    void Pop() {
        --saved;
        --size;
        memmove(indices, indices + 1, size);
    }
};

extern u32 count;
extern Definition *tags;
void Load(const ConfigFile &config, u32 size);
void Refresh();
const Definition *NextUnlock();
void AcknowledgeUnlock(const Definition &tag);
void FinishRace(u8 playerId);
void CheckRatings(u32 pid, u32 vr, u32 br);
bool IsUnlocked(u32 id);
void Select(u32 id);
const Definition *Selected();
u16 SendTag();
const Definition *ReceiveTag(u16 code);
bool SetResultTag(LayoutUIControl &control, const Definition *tag);
void ClearColor(LayoutUIControl &control, bool globe = false);
void Show(LayoutUIControl &control, const char *pane, const Definition &tag, const wchar_t *friendCode = nullptr);
}  // namespace Tag
}  // namespace Pulsar

#endif
