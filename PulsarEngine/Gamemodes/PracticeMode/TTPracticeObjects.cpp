#include <kamek.hpp>
#include <Gamemodes/PracticeMode/TTPractice.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/Objects/Collidable/Itembox/Itembox.hpp>
#include <MarioKartWii/Objects/KCL/ExternalKCL/VolcanoPiece.hpp>

namespace Pulsar {
namespace TTPractice {

static void UpdateItembox(Objects::Itembox &itembox) {
    if (IsEnabled() && !AreItemBoxesEnabled()) {
        itembox.isActive = 0;
        itembox.timer = 0;
        itembox.respawnTime = 0x7fffffff;
        itembox.DisableCollision();
        itembox.ToggleVisible(false);
        return;
    }
    itembox.Itembox::Update();
}
kmWritePointer(0x808d7bd4, UpdateItembox);

// ObjectsMgr::CreateAllObjects skips item boxes both when the item mode is ITEMS_NONE and when ObjectsMgr::isTT is set.
// Both checks are bypassed while practice mode wants item boxes, everything else (like K_bomb_car) stays filtered out in TT.
extern "C" bool ShouldCreatePracticeItemBoxes() {
    return IsEnabled() && AreItemBoxesEnabled();
}

// 0x808274a8 lwz r0, itemMode / 0x808274ac cmpwi r0, ITEMS_NONE / 0x808274b0 bne
static asmFunc AllowPracticeItemBoxesInNoItemMode() {
    ASM(
        nofralloc;
        stwu sp, -0x10(sp);
        mflr r12;
        stw r12, 0x14(sp);
        stw r0, 0x8(sp);
        bl ShouldCreatePracticeItemBoxes;
        addi r3, r3, -1;  // false -> -1 (keep the item mode), true -> 0 (never equals ITEMS_NONE)
        lwz r0, 0x8(sp);
        and r0, r0, r3;
        lwz r12, 0x14(sp);
        mtlr r12;
        addi sp, sp, 0x10;
        cmpwi r0, 3;  // ITEMS_NONE, the comparison this hook replaced
        blr;)
}
kmBranch(0x808274ac, AllowPracticeItemBoxesInNoItemMode);
kmPatchExitPoint(AllowPracticeItemBoxesInNoItemMode, 0x808274b0);

// 0x8082757c lbz r0, ObjectsMgr::isTT(r15) / 0x80827580 cmpwi r0, 0 / 0x80827584 beq (creates it)
static asmFunc ClearIsTTForPracticeItemBoxes() {
    ASM(
        nofralloc;
        stwu sp, -0x10(sp);
        mflr r12;
        stw r12, 0x14(sp);
        bl ShouldCreatePracticeItemBoxes;
        addi r3, r3, -1;  // false -> -1 (keep isTT), true -> 0 (pretend this is not a time trial)
        lbz r0, 0x55(r15);
        and r0, r0, r3;
        lwz r12, 0x14(sp);
        mtlr r12;
        addi sp, sp, 0x10;
        blr;)
}
kmBranch(0x8082757c, ClearIsTTForPracticeItemBoxes);
kmPatchExitPoint(ClearIsTTForPracticeItemBoxes, 0x80827580);

// Volcano pieces never move while frozen: their animation is computed relative to the current race frame
static bool IsFrozen() {
    return IsEnabled() && IsObjectFreezeEnabled();
}

static u32 GetTimeOffset(u32 timeOffset) {
    return IsFrozen() ? Raceinfo::sInstance->raceFrames : timeOffset;
}

static void UpdateVolcanoPiece(Objects::VolcanoPiece &piece) {
    if (!IsFrozen())
        piece.VolcanoPiece::Update();
}
kmWritePointer(0x808d6720, UpdateVolcanoPiece);

static void UpdateVolcanoPieceKCL(Objects::VolcanoPiece &piece, const Vec3 &position, KCLBitfield accepted, bool isBiggerThanDefaultScale, float radius) {
    if (IsFrozen())
        piece.ObjectExternKCL::UpdateKCL(position, accepted, isBiggerThanDefaultScale, radius);
    else
        piece.VolcanoPiece::UpdateKCL(position, accepted, isBiggerThanDefaultScale, radius);
}
kmWritePointer(0x808d67ec, UpdateVolcanoPieceKCL);

static void UpdateVolcanoPieceCollisionPosition(Objects::VolcanoPiece &piece, u32 timeOffset) {
    piece.VolcanoPiece::UpdateCollisionPosition(GetTimeOffset(timeOffset));
}
kmWritePointer(0x808d682c, UpdateVolcanoPieceCollisionPosition);

static void SetVolcanoPieceYScale(Objects::VolcanoPiece &piece, u32 timeOffset) {
    piece.VolcanoPiece::SetYScale(GetTimeOffset(timeOffset));
}
kmWritePointer(0x808d6830, SetVolcanoPieceYScale);

static void UpdateVolcanoPieceDiffPosVector(Objects::VolcanoPiece &piece, const Vec3 &src) {
    const Vec3 zero(0.0f, 0.0f, 0.0f);
    piece.VolcanoPiece::UpdateDiffPosVector(IsFrozen() ? zero : src);
}
kmWritePointer(0x808d6834, UpdateVolcanoPieceDiffPosVector);

static bool IsVolcanoPieceCollidingNoTriangleCheckImpl(
  Objects::VolcanoPiece &piece, const Vec3 &pos, const Vec3 &prevPos, KCLBitfield accepted, CollisionInfo *info, KCLTypeHolder *ret, u32 timeOffset, float radius) {
    return piece.VolcanoPiece::IsCollidingNoTriangleCheckImpl(pos, prevPos, accepted, info, ret, GetTimeOffset(timeOffset), radius);
}
kmWritePointer(0x808d6854, IsVolcanoPieceCollidingNoTriangleCheckImpl);

static bool IsVolcanoPieceCollidingImpl(
  Objects::VolcanoPiece &piece, const Vec3 &pos, const Vec3 &prevPos, KCLBitfield accepted, CollisionInfo *info, KCLTypeHolder *ret, u32 timeOffset, float radius) {
    return piece.VolcanoPiece::IsCollidingImpl(pos, prevPos, accepted, info, ret, GetTimeOffset(timeOffset), radius);
}
kmWritePointer(0x808d6858, IsVolcanoPieceCollidingImpl);

}  // namespace TTPractice
}  // namespace Pulsar
