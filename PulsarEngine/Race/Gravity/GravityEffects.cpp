#include <kamek.hpp>
#include <MarioKartWii/3D/Camera/CameraMgr.hpp>
#include <MarioKartWii/3D/Camera/RaceCamera.hpp>
#include <MarioKartWii/Effect/PlayerEffects.hpp>
#include <MarioKartWii/Math/Matrix.hpp>
#include <Race/Gravity/Gravity.hpp>
#include <Race/Gravity/GravityMath.hpp>

namespace Pulsar {
namespace Race {
namespace Gravity {

using namespace GMath;

static void BlooperBasis(Mtx34 &matrix, const Kart::Link &kart) {
    const KartGravity &gravity = GetKartGravity(kart);
    if (gravity.isCameraCustom || gravity.isCustom) {
        Vec3 up = gravity.cameraUp;
        const RaceCameraMgr *manager = RaceCameraMgr::sInstance;
        const u32 screen = kart.GetScreenIdx();
        if (manager && screen < manager->cameraCount && manager->sortedCameras && manager->sortedCameras[screen]) {
            const EGG::Matrix34f &view = manager->sortedCameras[screen]->GetViewMatrix();
            Set(up, view.n10, view.n11, view.n12);
        }
        matrix.n01 = up.x;
        matrix.n11 = up.y;
        matrix.n21 = up.z;
        Vec3 forward(matrix.n02, matrix.n12, matrix.n22);
        Flatten(forward, up);
        if (LengthSq(forward) < VANILLA_MIN_LENGTH_SQ) {
            AnyPerpendicular(forward, up);
            matrix.n02 = forward.x;
            matrix.n12 = forward.y;
            matrix.n22 = forward.z;
        }
    }
    matrix.Orthonormalize();
}

static asmFunc BlooperBasisHook() {
    ASM(
        nofralloc;
        mr r4, r30;
        b BlooperBasis;)
}
kmCall(0x807a88c8, BlooperBasisHook);

static void ThunderPosition(EGG::Effect *effect, const Vec3 *position, const Effects::Player *player) {
    const KartGravity &gravity = GetKartGravity(player->playerId);
    effect->SetPos(*position);
    if (!TrackHasFields())
        return;

    // the effect keeps its matrix across frames, including after leaving a field
    Quat rotation;
    RotationBetween(rotation, WorldUp(), gravity.up, WorldRight());
    Mtx34 matrix;
    matrix.MakeQT(rotation, *position);
    effect->SetMtx(matrix);
}

static asmFunc ThunderPositionHook() {
    ASM(
        nofralloc;
        mr r5, r28;
        b ThunderPosition;)
}
kmCall(0x8069dc90, ThunderPositionHook);
kmCall(0x8069ddbc, ThunderPositionHook);
kmCall(0x8069de5c, ThunderPositionHook);
kmCall(0x8069e100, ThunderPositionHook);

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar
