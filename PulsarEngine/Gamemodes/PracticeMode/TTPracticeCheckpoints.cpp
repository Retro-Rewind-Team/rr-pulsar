/**
 * Direct port from mkw-sp Checkpoint Display
 *
 * Licensed under MIT. (See LICENSE_mkw-sp)
 *
 * Copyright 2021-2023 Pablo Stebler

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 *
 * https://github.com/mkw-sp/mkw-sp/blob/main/payload/sp/3d/Checkpoints.cc
 */

#include <kamek.hpp>
#include <Gamemodes/PracticeMode/TTPractice.hpp>
#include <Settings/Settings.hpp>
#include <MarioKartWii/3D/Camera/Camera.hpp>
#include <MarioKartWii/3D/Scn/Renderer.hpp>
#include <MarioKartWii/3D/Scn/ScnMgr.hpp>
#include <MarioKartWii/KMP/KMPManager.hpp>
#include <Race/Checkpoint3D.hpp>
#include <core/rvl/gx/GX.hpp>

namespace Pulsar {
namespace TTPractice {

static const float CHECKPOINT_HALF_HEIGHT = 5000.0f;
static const u8 CHECKPOINT_ALPHA = 75;
static const u8 REGULAR_CHECKPOINT_TYPE = 0xff;

static void SetupCheckpointGX(const EGG::Matrix34f &viewMtx) {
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
    GX::SetZMode(true, GX::GX_LEQUAL, false);
    GX::SetCullMode(GX::GX_CULL_NONE);
    GX::LoadPosMtxImm(viewMtx.element, 0);
    GX::SetCurrentMtx(0);
}

static void OffsetAlong(Vec3 &out, const Vec3 &point, const Vec3 &direction, float amount) {
    out = Vec3(point.x + direction.x * amount, point.y + direction.y * amount, point.z + direction.z * amount);
}

// Draws a translucent wall between the checkpoint's two points: the 3D gate on courses that have
// them, otherwise a vertical wall centered on its respawn point's height
static void DrawCheckpoint(const KMP::Manager &kmp, u16 idx, const CKPT &checkpoint, u8 r, u8 g, u8 b) {
    Vec3 corners[4];
    Vec3 left, right, up;
    float above, below;
    if (Race::Checkpoint3D::GetGate(idx, left, right, up, above, below)) {
        if (above <= 0.0f)
            above = CHECKPOINT_HALF_HEIGHT;
        if (below <= 0.0f)
            below = CHECKPOINT_HALF_HEIGHT;
        OffsetAlong(corners[0], left, up, above);
        OffsetAlong(corners[1], left, up, -below);
        OffsetAlong(corners[2], right, up, -below);
        OffsetAlong(corners[3], right, up, above);
    } else {
        if (checkpoint.respawn >= kmp.jgptSection->pointCount)
            return;
        const KMP::Holder<JGPT> *respawn = kmp.jgptSection->holdersArray[checkpoint.respawn];
        if (respawn == nullptr || respawn->raw == nullptr)
            return;

        const float top = respawn->raw->position.y + CHECKPOINT_HALF_HEIGHT;
        const float bottom = respawn->raw->position.y - CHECKPOINT_HALF_HEIGHT;
        corners[0] = Vec3(checkpoint.leftPoint.x, top, checkpoint.leftPoint.z);
        corners[1] = Vec3(checkpoint.leftPoint.x, bottom, checkpoint.leftPoint.z);
        corners[2] = Vec3(checkpoint.rightPoint.x, bottom, checkpoint.rightPoint.z);
        corners[3] = Vec3(checkpoint.rightPoint.x, top, checkpoint.rightPoint.z);
    }

    GX::Begin(GX::GX_QUADS, GX::GX_VTXFMT0, 4);
    for (u32 i = 0; i < 4; ++i) {
        GX_Position3f32(corners[i].x, corners[i].y, corners[i].z);
        GX_Color4u8(r, g, b, CHECKPOINT_ALPHA);
    }
    GXEnd();
}

static void DrawCheckpoints(GameScreen *screen) {
    if (!IsEnabled() || !Settings::Mgr::IsCreated())
        return;
    const u8 displayMode = Settings::Mgr::Get().GetSettingValue(Settings::SETTING_TTPRACTICE_CHECKPOINTDISPLAY);
    if (displayMode == TTPRACTICE_CHECKPOINTDISPLAY_DISABLED)
        return;

    if (screen == nullptr && Renderer::cur[0] != nullptr)
        screen = &Renderer::cur[0]->screen;
    if (screen == nullptr || screen->perspectiveCam == nullptr)
        return;

    const KMP::Manager *kmp = KMP::Manager::sInstance;
    if (kmp == nullptr || kmp->ckptSection == nullptr || kmp->jgptSection == nullptr)
        return;

    SetupCheckpointGX(screen->perspectiveCam->GetViewMatrix());
    for (u16 i = 0; i < kmp->ckptSection->pointCount; ++i) {
        const KMP::Holder<CKPT> *holder = kmp->ckptSection->holdersArray[i];
        if (holder == nullptr || holder->raw == nullptr)
            continue;

        const CKPT &checkpoint = *holder->raw;
        if (checkpoint.type != REGULAR_CHECKPOINT_TYPE)
            DrawCheckpoint(*kmp, i, checkpoint, 0xb0, 0x40, 0xff);
        else if (displayMode == TTPRACTICE_CHECKPOINTDISPLAY_ALL)
            DrawCheckpoint(*kmp, i, checkpoint, 0x20, 0x8c, 0xff);
    }
}

static void DrawModels(ScnMgr &scnMgr, GameScreen *screen) {
    scnMgr.DrawModelsImpl(screen);
    DrawCheckpoints(screen);
}
kmCall(0x805b1d40, DrawModels);

}  // namespace TTPractice
}  // namespace Pulsar
