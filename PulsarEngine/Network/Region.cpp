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
    register u8 friendRegionId;
    asm(mr friendRegionId, r0;);
    // Competitive rooms can't be joined through friends; curType is the unjoinable regional type
    const u32 region = System::sInstance->netMgr.region;
    if ((region >= REGION_COMP_RETRO && region <= REGION_COMP_VANILLA) || (friendRegionId >= REGION_COMP_RETRO && friendRegionId <= REGION_COMP_VANILLA))
        return curType;
    if ((System::sInstance->netMgr.region == REGION_RETROS || System::sInstance->netMgr.region == REGION_OTT || System::sInstance->netMgr.region == REGION_200
          || System::sInstance->netMgr.region == REGION_ITEMRAIN || System::sInstance->netMgr.region == REGION_BATTLE || System::sInstance->netMgr.region == REGION_BATTLE_ELIM
          || System::sInstance->netMgr.region == REGION_CTS || System::sInstance->netMgr.region == REGION_REGS)
      || (friendRegionId == REGION_RETROS || friendRegionId == REGION_OTT || friendRegionId == REGION_200 || friendRegionId == REGION_ITEMRAIN || friendRegionId == REGION_BATTLE
        || friendRegionId == REGION_BATTLE_ELIM || friendRegionId == REGION_CTS || friendRegionId == REGION_REGS)) {
        if (curType == 7)
            return 6;
        return 9;
    }
    if (System::sInstance->netMgr.region != friendRegionId)
        return curType;
    if (curType == 7)
        return 6;
    return 9;
}
kmBranch(0x8065a03c, GetFriendsSearchType);
kmBranch(0x8065a088, GetFriendsSearchType);

static u32 PatchRKNetControllerRegion() {
    return System::sInstance->netMgr.region;
}
kmCall(0x80653640, PatchRKNetControllerRegion);
kmWrite32(0x80653644, 0x7c651b78);
kmCall(0x806536ac, PatchRKNetControllerRegion);  // for battle
kmWrite32(0x806536b0, 0x7c661b78);

}  // namespace Network
}  // namespace Pulsar
