#ifndef _PULSAR_GRAVITY_
#define _PULSAR_GRAVITY_

#include <kamek.hpp>
#include <MarioKartWii/Math/Vector.hpp>

// kmp area type 71
// shape selects the fallback volume (box or cylinder)
// enemyRouteId selects a volume or the next gate index (0xff for default shape or end of path)
// routeId selects the field mode, defaulting to parallel
// setting1 stores gravity in thousandths (0 and 1300 both give normal gravity)
// setting2 sets the entry and exit blend time in frames
// priority resolves overlaps and the low byte at 0x2e stores field flags
// at unit scale, volumes extend 5000 units along local +/-x and +/-z
// and 10000 units above the base. spheres are centered halfway up.
// path gates span the same rectangle at z = 0 and face along local +z

namespace Kart {
class Physics;
class WheelPhysicsHolder;
class Link;
}  // namespace Kart

namespace Pulsar {
namespace Race {
namespace Gravity {

static const u8 AREA_TYPE = 71;
static const float VANILLA_GRAVITY = 1.3f;
static const u16 DEFAULT_BLEND_FRAMES = 10;
static const u16 CAMERA_MIN_BLEND_FRAMES = 30;
static const u8 MAX_PLAYERS = 12;

static const float AREA_HALF_SIZE = 5000.0f;
static const float AREA_HEIGHT = 10000.0f;

static inline float StrengthFromSetting(u16 setting1) {
    if (setting1 == 0)
        return 1.0f;
    const float strength = static_cast<float>(setting1) / (VANILLA_GRAVITY * 1000.0f);
    return strength > 10.0f ? 10.0f : strength;
}

static inline u16 BlendFramesFromSetting(u16 setting2) {
    if (setting2 == 0)
        return DEFAULT_BLEND_FRAMES;
    return setting2 > 600 ? 600 : setting2;
}

enum VolumeShape {
    VOLUME_BOX = 0,
    VOLUME_CYLINDER = 1,
    VOLUME_SPHERE = 2,
};

enum FieldMode {
    FIELD_PARALLEL = 0,
    FIELD_POINT_ATTRACT = 1,
    FIELD_POINT_REPEL = 2,
    FIELD_AXIS_ATTRACT = 3,
    FIELD_AXIS_REPEL = 4,
    FIELD_PATH = 5,
    FIELD_MODE_COUNT
};

enum FieldFlags {
    FLAG_RESET_ON_EXIT = 0x1,  // release airborne karts on exit
    FLAG_CAMERA_WORLD_UP = 0x2,
};

struct KartGravity {
    Vec3 up;
    Vec3 down;
    float strength;  // multiplier relative to normal gravity
    s16 fieldId;  // area or chain index, -1 outside fields
    bool isCustom;
    Vec3 cameraUp;  // blends independently at field boundaries
    bool isCameraCustom;
};

const KartGravity &GetKartGravity(u8 playerIdx);
const KartGravity &GetKartGravity(const Kart::Link &kart);

// returns nullptr until the kart has been updated
const KartGravity *FindKartGravity(const Kart::Physics *physics);

// samples without blending and returns false with normal gravity outside fields
bool SampleGravityAt(const Vec3 &pos, Vec3 &upOut, float &strengthOut, u8 *flagsOut = nullptr);

// camera lookahead uses the same airborne field rules as the kart
struct CameraUpSample {
    Vec3 up;
    s16 fieldId;  // -1 outside of every field
    bool hasForward;  // only paths know which way the road goes
    Vec3 forward;
};

void SampleCameraUpFor(u8 playerIdx, const Vec3 &pos, CameraUpSample &out);
bool TrackHasFields();
void UpdateKartGravity(Kart::Link &kart);
bool HasFallenOutOfField(u8 playerIdx);
bool IsRealigningInAir(u8 playerIdx);
void SnapToFieldNextFrame(u8 playerIdx);
void RedirectWheelGravityVector(const Kart::WheelPhysicsHolder &holder, Vec3 &gravityVector);

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar

#endif
