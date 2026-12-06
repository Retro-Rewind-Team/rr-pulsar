#include <MarioKartWii/System/Identifiers.hpp>
#include <PulsarSystem.hpp>
#include <RetroRewind.hpp>
#include <Network/Comp/CompMode.hpp>

namespace Pulsar {
namespace UI {

static SectionId GetFFASectionId(SectionId id) {
    id = Comp::SetCompToPrivateLobby(id);
    if (System::sInstance->IsContext(PULSAR_FFA)) {
        switch (id) {
            case SECTION_P1BATTLE:
                return SECTION_P1VS;
            case SECTION_P2BATTLE:
                return SECTION_P2VS;
            case SECTION_P3BATTLE:
                return SECTION_P3VS;
            case SECTION_P4BATTLE:
                return SECTION_P4VS;
            case SECTION_P1_WIFI_FRIEND_BALLOON:
            case SECTION_P1_WIFI_FRIEND_COIN:
                return SECTION_P1_WIFI_FRIEND_VS;
            case SECTION_P2_WIFI_FRIEND_BALLOON:
            case SECTION_P2_WIFI_FRIEND_COIN:
                return SECTION_P2_WIFI_FRIEND_VS;
            default:
                return id;
        }
    } else if (System::sInstance->IsContext(PULSAR_VR) && !System::sInstance->IsContext(PULSAR_MODE_KO)) {
        switch (id) {
            case SECTION_P1_WIFI_FRIEND_VS:
                return SECTION_P1_WIFI_VS;
            case SECTION_P2_WIFI_FRIEND_VS:
                return SECTION_P2_WIFI_VS;
            case SECTION_P1_WIFI_FROOM_VS_VOTING:
                return SECTION_P1_WIFI_VS_VOTING;
            case SECTION_P2_WIFI_FROOM_VS_VOTING:
                return SECTION_P2_WIFI_VS_VOTING;
            default:
                return id;
        }
    }
    return id;
}

// r5 and r7 are already set by the section init before this call
static asmFunc FFAResults() {
    ASM(
        nofralloc;
        stwu r1, -0x40(r1);
        stw r0, 0x10(r1);
        mflr r0;
        stw r0, 0x44(r1);
        stw r3, 0x8(r1);
        stw r5, 0x14(r1);
        stw r6, 0x18(r1);
        stw r7, 0x1C(r1);
        stw r8, 0x20(r1);
        stw r9, 0x24(r1);
        stw r10, 0x28(r1);
        stw r11, 0x2C(r1);
        stw r12, 0x30(r1);

        mr r3, r4;
        bl GetFFASectionId;

        mr r31, r3;
        mr r4, r3;

        lwz r3, 0x8(r1);
        lwz r5, 0x14(r1);
        lwz r6, 0x18(r1);
        lwz r7, 0x1C(r1);
        lwz r8, 0x20(r1);
        lwz r9, 0x24(r1);
        lwz r10, 0x28(r1);
        lwz r11, 0x2C(r1);
        lwz r12, 0x30(r1);
        lwz r0, 0x44(r1);
        mtlr r0;
        lwz r0, 0x10(r1);
        addi r1, r1, 0x40;
        blr;
    )
}
kmCall(0x80621e1c, FFAResults);

// Large loose-patched menu archives leave less room for per-section layout data.
// Globe already uses dynamic heap 0; use the same heap for regular menu sections.
kmWrite32(0x80621f4c, 0x80840c94);

}  // namespace UI
}  // namespace Pulsar
