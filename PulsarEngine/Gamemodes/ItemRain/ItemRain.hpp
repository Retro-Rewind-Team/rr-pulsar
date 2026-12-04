#include <MarioKartWii/System/Identifiers.hpp>
#include <PulsarSystem.hpp>
#include <GlobalFunction.hpp>

namespace Item {
class Obj;
}

namespace Pulsar {
namespace ItemRain {

inline bool IsItemRainEnabled() {
    const System *system = System::sInstance;
    const GameMode mode = Racedata::sInstance->racesScenario.settings.gamemode;
    return !IsTimeTrialOrGhostMode(mode) && !system->IsContext(PULSAR_MODE_OTT) && (system->IsContext(PULSAR_ITEMMODERAIN) || system->IsContext(PULSAR_ITEMMODESTORM));
}

}  // namespace ItemRain
}  // namespace Pulsar
