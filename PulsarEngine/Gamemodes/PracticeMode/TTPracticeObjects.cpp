#include <kamek.hpp>
#include <include/c_string.h>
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

static int CompareHiddenItembox(const char *objectName, const char *hiddenName) {
    if (IsEnabled() && AreItemBoxesEnabled())
        return 1;
    return strcmp(objectName, hiddenName);
}
kmCall(0x808275a4, CompareHiddenItembox);
kmCall(0x808275cc, CompareHiddenItembox);
kmCall(0x808275f4, CompareHiddenItembox);
kmCall(0x80827644, CompareHiddenItembox);
kmCall(0x8082766c, CompareHiddenItembox);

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
