#include <kamek.hpp>
#include <Gamemodes/PracticeMode/TTPractice.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>
#include <MarioKartWii/Item/ItemPlayer.hpp>
#include <MarioKartWii/UI/Ctrl/CtrlRace/CtrlRaceItemWindow.hpp>
#include <core/rvl/gx/GX.hpp>

namespace Pulsar {
namespace TTPractice {

static const u16 GOLDEN_TIMER_FRAMES = 480;
static const u16 GOLDEN_WARNING_FRAMES = 120;
static const float GOLDEN_BAR_HEIGHT = 4.0f;
static const u8 GOLDEN_BAR_GREEN = 220;
static const u8 GOLDEN_BAR_ALPHA = 220;

static void SetupGoldenBarGX() {
    GX::ClearVtxDesc();
    GX::SetVtxDesc(GX::GX_VA_POS, GX::GX_DIRECT);
    GX::SetVtxDesc(GX::GX_VA_CLR0, GX::GX_DIRECT);
    GX::SetVtxAttrFmt(GX::GX_VTXFMT0, GX::GX_VA_POS, GX::GX_POS_XYZ, GX::GX_F32, 0);
    GX::SetVtxAttrFmt(GX::GX_VTXFMT0, GX::GX_VA_CLR0, GX::GX_CLR_RGBA, GX::GX_RGBA8, 0);
    GX::SetNumTexGens(0);
    GX::SetNumChans(1);
    GX::SetChanCtrl(GX::GX_COLOR0A0, false, GX::GX_SRC_REG, GX::GX_SRC_VTX, GX::GX_LIGHT_NULL, GX::GX_DF_NONE, GX::GX_AF_NONE);
    GX::SetTevOrder(GX::GX_TEVSTAGE0, GX::GX_TEXCOORD_NULL, GX::GX_TEXMAP_NULL, GX::GX_COLOR0A0);
    GX::SetTevOp(GX::GX_TEVSTAGE0, GX::GX_PASSCLR);
    GX::SetNumTevStages(1);
    GX::SetBlendMode(GX::GX_BM_BLEND, GX::GX_BL_SRCALPHA, GX::GX_BL_INVSRCALPHA, GX::GX_LO_CLEAR);
    GX::SetZMode(false, GX::GX_ALWAYS, false);

    Mtx identity = {
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
    };
    GX::LoadPosMtxImm(identity, 0);
    GX::SetCurrentMtx(0);
}

static void DrawGoldenBar(float left, float top, float width, float height, u8 green) {
    SetupGoldenBarGX();
    GX::Begin(GX::GX_QUADS, GX::GX_VTXFMT0, 4);
    GX_Position3f32(left, top, 0.0f);
    GX_Color4u8(255, green, 0, GOLDEN_BAR_ALPHA);
    GX_Position3f32(left + width, top, 0.0f);
    GX_Color4u8(255, green, 0, GOLDEN_BAR_ALPHA);
    GX_Position3f32(left + width, top - height, 0.0f);
    GX_Color4u8(255, green, 0, GOLDEN_BAR_ALPHA);
    GX_Position3f32(left, top - height, 0.0f);
    GX_Color4u8(255, green, 0, GOLDEN_BAR_ALPHA);
    GXEnd();
}

static void DrawGoldenTimer(CtrlRaceItemWindow &itemWindow) {
    const u8 playerId = itemWindow.GetPlayerId();
    if (playerId >= 12)
        return;

    const Item::PlayerInventory &inventory = Item::Manager::sInstance->players[playerId].inventory;
    if (inventory.currentItemId != GOLDEN_MUSHROOM || !inventory.hasGolden || inventory.goldenTimer == 0)
        return;

    nw4r::lyt::Pane *frame = itemWindow.hilight_next;
    if (frame == nullptr)
        return;

    const float scaleX = frame->effectiveMtx[0][0];
    const float scaleY = frame->effectiveMtx[1][1];
    const float fullWidth = (frame->size.x - 12.0f) * scaleX;
    if (fullWidth <= 0.0f)
        return;

    float remaining = 1.0f;
    if (inventory.goldenTimer <= GOLDEN_TIMER_FRAMES)
        remaining = static_cast<float>(inventory.goldenTimer) / static_cast<float>(GOLDEN_TIMER_FRAMES);
    const float left = frame->effectiveMtx[0][3] - fullWidth * 0.5f;
    // The glass texture's interior sits slightly above the pane's center
    const float top = frame->effectiveMtx[1][3] - (frame->size.z * 0.4f + 1.875f) * scaleY;
    const u8 green = inventory.goldenTimer <= GOLDEN_WARNING_FRAMES ? 0 : GOLDEN_BAR_GREEN;

    // Draw the item window's glass frame again, compressed beneath the item window
    Mtx originalMtx;
    memcpy(originalMtx, frame->effectiveMtx, sizeof(originalMtx));
    frame->effectiveMtx[1][3] -= (frame->size.z * 0.4f + 4.0f) * scaleY;
    for (u32 i = 0; i < 3; ++i) frame->effectiveMtx[1][i] *= 6.5f / frame->size.z;
    GX::SetZMode(false, GX::GX_ALWAYS, false);
    frame->DrawSelf(SectionMgr::sInstance->curSection->drawInfo);
    memcpy(frame->effectiveMtx, originalMtx, sizeof(originalMtx));

    DrawGoldenBar(left, top, fullWidth * remaining, GOLDEN_BAR_HEIGHT * scaleY, green);
}

static void DrawItemWindow(CtrlRaceItemWindow &itemWindow, u32 curZIdx) {
    itemWindow.LayoutUIControl::Draw(curZIdx);
    if (!IsEnabled() || itemWindow.isHidden || itemWindow.IsInactive())
        return;
    if (itemWindow.parentGroup->parentControl != nullptr || curZIdx == itemWindow.zIdx)
        DrawGoldenTimer(itemWindow);
}
kmWritePointer(0x808d3cdc, DrawItemWindow);

}  // namespace TTPractice
}  // namespace Pulsar
