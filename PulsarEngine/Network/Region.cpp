#include <kamek.hpp>
#include <core/rvl/DWC/DWC.hpp>
#include <PulsarSystem.hpp>
#include <Settings/Settings.hpp>
#include <Network/WiiLink.hpp>
#include <Network/Network.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>

namespace Pulsar {
namespace Network {

static void PatchLoginRegion() {
    WWFC_CUSTOM_REGION = System::sInstance->netMgr.region;
    char path[0x9];
    snprintf(path, 0x9, "%08d", System::sInstance->netMgr.region + 100000);
    for (int i = 0; i < 8; ++i) {
        DWC::loginRegion[i] = path[i];
    }
}
BootHook LoginRegion(PatchLoginRegion, 2);

int PatchRegion(char *path, u32 len, const char *fmt, const char *mode) {
    return snprintf(path, len, fmt, mode, System::sInstance->netMgr.region);
}
kmCall(0x8065921c, PatchRegion);
kmCall(0x80659270, PatchRegion);
kmCall(0x80659734, PatchRegion);
kmCall(0x80659788, PatchRegion);

static int GetFriendsSearchType(int curType, u32 regionId) {
    const WW::Mode *mode = WW::Find(regionId);
    const WW::Mode *local = WW::Find(System::sInstance->netMgr.region);
    if (!mode || mode->IsCompetitive() || (local && local->IsCompetitive()) || mode->battle != (curType == 10))
        return curType;
    return mode->battle ? RKNet::SEARCH_TYPE_BT_REGIONAL : RKNet::SEARCH_TYPE_VS_REGIONAL;
}
kmBranch(0x8065a03c, GetFriendsSearchType);
kmBranch(0x8065a088, GetFriendsSearchType);

// Pass the unsigned friend region in r4 before the C++ prologue uses r0.
kmWrite32(0x8065a038, 0x5404063e);
kmWrite32(0x8065a084, 0x5404063e);

static u32 PatchRKNetControllerRegion() {
    return System::sInstance->netMgr.region;
}
kmCall(0x80653640, PatchRKNetControllerRegion);
kmWrite32(0x80653644, 0x7c651b78);
kmCall(0x806536ac, PatchRKNetControllerRegion);  // for battle
kmWrite32(0x806536b0, 0x7c661b78);

}  // namespace Network
}  // namespace Pulsar
