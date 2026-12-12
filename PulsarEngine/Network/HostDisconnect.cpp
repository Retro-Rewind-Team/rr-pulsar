#include <PulsarSystem.hpp>
#include <kamek.hpp>
#include <runtimeWrite.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <core/rvl/DWC/DWCCore.hpp>
#include <Network/PhantomRacer.hpp>
#include <GlobalFunction.hpp>
#include <Network/Comp/CompRaceResults.hpp>

namespace Pulsar {
namespace Network {

static const s32 HOST_DISCONNECT_ERROR_CODE = 69650;  // Custom error code for host disconnect

typedef void (*SetDisconnectInfoFn)(RKNet::Controller *, s32, s32);
kmRuntimeUse(0x80656920);

static void OnConnectionClosed(RKNet::Controller *controller, u32 aid) {
    const RKNet::ControllerSub &sub = controller->subs[controller->currentSub];
    const u8 hostAid = sub.hostAid;
    const bool isLocalHost = sub.localAid == hostAid;
    Comp::DisconnectPlayer(static_cast<u8>(aid));

    if (!isLocalHost && aid != hostAid) {
        MarkPhantomAid(aid);
        return;
    }

    ClearPhantomAid(aid);
    controller->ProcessPlayerDisconnect(aid);

    // 2. Check for host disconnect in friend room
    if (IsFriendRoom() && Pulsar::System::sInstance->IsContext(PULSAR_VR)) {
        if (!isLocalHost && aid == hostAid) {
            // Host disconnected, trigger local disconnect for everyone else
            const SetDisconnectInfoFn setDisconnectInfo = reinterpret_cast<SetDisconnectInfoFn>(kmRuntimeAddr(0x80656920));
            setDisconnectInfo(controller, 1, HOST_DISCONNECT_ERROR_CODE);
        }
    }
}
kmCall(0x80658874, OnConnectionClosed);

}  // namespace Network
}  // namespace Pulsar
