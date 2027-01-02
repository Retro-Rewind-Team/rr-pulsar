#include <AutoTrackSelect/ExpFroomMessages.hpp>
#include <Settings/Settings.hpp>
#include <Settings/SettingsParam.hpp>
#include <SlotExpansion/CupsConfig.hpp>
#include <SlotExpansion/UI/ExpansionUIMisc.hpp>
#include <Network/FriendStatusColors.hpp>

namespace Pulsar {
namespace UI {
bool ExpFroomMessages::isOnModeSelection = false;
s32 ExpFroomMessages::clickedButtonIdx = 0;

static void OnStartButtonFroomMsgActivate() {
    register ExpFroomMessages *msg;
    asm(mr msg, r31;);
    msg->msgCount = WW::firstLaunch + WW::LaunchCount();
}
kmCall(0x805dc480, OnStartButtonFroomMsgActivate);

u32 CorrectModeButtonsBMG(const RKNet::ROOMPacket &packet) {
    register u32 rowIdx;
    asm(mr rowIdx, r24;);  // r24 contains the actual message index
    register const ExpFroomMessages *messages;
    asm(mr messages, r19;);
    u32 bmgId;
    bmgId = Pages::FriendRoomManager::GetMessageBmg(packet, 0);

    if (rowIdx == 1)
        return BMG_EXTENDEDTEAMS_PLAY;
    if (const WW::Mode *mode = WW::Launch(rowIdx))
        return mode->launch;

    if (rowIdx == 0) {
        const bool isOTT = Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_OTTONLINE) == OTTSETTING_ONLINE_NORMAL;
        const bool isKO = Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_KOENABLED) != KOSETTING_DISABLED;
        const bool isRoyale = Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_KOROYALEENABLED) == KOROYALESETTING_ENABLED;

        if (isOTT && isKO) {
            bmgId = BMG_PLAY_OTTKO;
        } else if (isKO && isRoyale && !isOTT) {
            bmgId = BMG_PLAY_KOROYALE;
        } else if (isOTT) {
            bmgId = BMG_PLAY_OTT;
        } else if (isRoyale) {
            bmgId = BMG_PLAY_ROYALE;
        } else if (isKO) {
            bmgId = BMG_PLAY_KO;
        } else {
            bmgId = BMG_PLAY_GP;
        }
    }
    return bmgId;
}
kmCall(0x805dcb74, CorrectModeButtonsBMG);

static void RemapAndStoreSentMessage() {
    register u32 packet;
    register u32 manager;
    asm(mr packet, r30;);
    asm(mr manager, r28;);

    const u32 messageType = (packet >> 24) & 0xFF;
    u32 message = (packet >> 8) & 0xFFFF;
    const bool isExtendedTeamsStart = messageType == 1 && message == 1;  // Team VS row starts an Extended Team VS, stored locally as a regular VS start
    const WW::Mode *launch = messageType == 1 ? WW::Launch(message) : 0;
    if (isExtendedTeamsStart || launch)
        packet = (packet & 0xFF0000FF) | (launch && launch->battle ? 2 << 8 : 0);

    *(volatile u32 *)((u8 *)manager + 0x2c60) = packet;
}
kmCall(0x805dce38, RemapAndStoreSentMessage);

void CorrectRoomStartButton(Pages::Globe::MessageWindow &control, u32 bmgId, Text::Info *info) {
    Network::SetGlobeMsgColor(control, -1);
    if (bmgId == BMG_PLAY_GP || bmgId == BMG_PLAY_TEAM_GP) {
        const u32 hostContext = System::sInstance->netMgr.hostContext;
        const u32 hostContext2 = System::sInstance->netMgr.hostContext2;
        const bool isOTT = hostContext & (1 << PULSAR_MODE_OTT);
        const bool isKO = hostContext & (1 << PULSAR_MODE_KO) || hostContext & (1 << PULSAR_MODE_LAPKO) || hostContext2 & (1 << PULSAR_MODE_BATTLEROYALE);
        const bool isExtendedTeam = hostContext & (1 << PULSAR_EXTENDEDTEAMS);
        const bool isRoyale = hostContext2 & (1 << PULSAR_MODE_BATTLEROYALE);

        {
            if (isOTT && isKO) {
                bmgId = BMG_PLAY_OTTKO;
            } else if (isRoyale && isKO && !isOTT) {
                bmgId = BMG_PLAY_KOROYALE;
            } else if (isOTT) {
                bmgId = BMG_PLAY_OTT;
            } else if (isRoyale) {
                bmgId = BMG_PLAY_ROYALE;
            } else if (isKO) {
                bmgId = BMG_PLAY_KO;
            } else if (isExtendedTeam) {
                bmgId = BMG_EXTENDEDTEAMS_PLAY;
            }
        }
    }
    const WW::Mode *launch = WW::Find(System::sInstance->netMgr.launchRegion);
    if (launch)
        bmgId = launch->launch;
    control.SetMessage(bmgId, info);
}
kmCall(0x805e4df4, CorrectRoomStartButton);

}  // namespace UI
}  // namespace Pulsar
