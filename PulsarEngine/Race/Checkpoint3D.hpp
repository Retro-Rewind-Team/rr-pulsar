#ifndef _PULSAR_CHECKPOINT3D_
#define _PULSAR_CHECKPOINT3D_

#include <kamek.hpp>
#include <MarioKartWii/Math/Vector.hpp>

namespace Pulsar {
namespace Race {
namespace Checkpoint3D {

// bound the checkpoint extension by the archived file size
void SetKmpSize(u32 size);

// zero height limits are unbounded. returns false on courses without 3d gates
bool GetGate(u16 checkpointIdx, Vec3 &left, Vec3 &right, Vec3 &up, float &above, float &below);

}  // namespace Checkpoint3D
}  // namespace Race
}  // namespace Pulsar

#endif
