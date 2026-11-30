#ifndef _PULSAR_TTPRACTICE_
#define _PULSAR_TTPRACTICE_

#include <kamek.hpp>
#include <MarioKartWii/System/Identifiers.hpp>

class Object;

namespace Pulsar {
namespace TTPractice {

void SetPracticeMode(bool enabled);
ItemId GetStartingItem(u32 hudSlotId);
bool IsEnabled();
bool AreItemBoxesEnabled();
bool IsObjectFreezeEnabled();
bool IsObjectFrozen(const Object &object);

}  // namespace TTPractice
}  // namespace Pulsar

#endif
