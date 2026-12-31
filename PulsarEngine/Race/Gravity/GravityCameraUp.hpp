#ifndef _PULSAR_GRAVITY_CAMERA_UP_
#define _PULSAR_GRAVITY_CAMERA_UP_

#include <kamek.hpp>
#include <MarioKartWii/Math/Vector.hpp>

// the difference between the camera and kart up vectors controls how far the view leads the kart

namespace Kart {
class Link;
}  // namespace Kart

namespace Pulsar {
namespace Race {
namespace Gravity {

struct EasedCameraUp {
    Vec3 up;  // the camera's own up
    Vec3 kartUp;  // the up vanilla sees the kart standing on
    Vec3 springUp;
    // angular velocities in radians per frame
    Vec3 turnSpeed;
    Vec3 kartTurnSpeed;
};

bool IsCameraUpEased();

void StartCameraUp(const Kart::Link &kart, EasedCameraUp &eased);

void StepCameraUp(const Kart::Link &kart, EasedCameraUp &eased);

}  // namespace Gravity
}  // namespace Race
}  // namespace Pulsar

#endif
