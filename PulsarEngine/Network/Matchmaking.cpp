#include <kamek.hpp>
#include <runtimeWrite.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/RKNet/USER.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <IO/RRRating.hpp>
#include <Settings/Settings.hpp>
#include <UI/PlayerCount.hpp>
#include <GlobalFunction.hpp>
#include <Network/Comp/CompLobby.hpp>

namespace Pulsar {
namespace Network {

kmRuntimeUse(0x8011d2b0);
kmRuntimeUse(0x8011d1e4);
kmRuntimeUse(0x8011e488);
kmRuntimeUse(0x8011e480);
kmRuntimeUse(0x8011e490);
kmRuntimeUse(0x8011e384);
kmRuntimeUse(0x800d1984);
static u32 sPreviousRoomGroupId = 0;
extern "C" u32 sMatchmakingTimeoutMs = 0x4e20;

static void RememberPreviousPublicRoomGroupId(const RKNet::Controller *controller) {
    if (controller == nullptr || !IsPublicRoom())
        return;

    const u32 currentSub = static_cast<u32>(controller->currentSub) & 1;
    for (u32 i = 0; i < 2; ++i) {
        const u32 groupId = controller->subs[(currentSub + i) & 1].groupId;
        if (groupId != 0) {
            sPreviousRoomGroupId = groupId;
            return;
        }
    }
}

static bool IsInfiniteMatchmakingEnabled() {
    int totalPlayers = 0;
    PlayerCount::GetNumbersTotal(totalPlayers);
    return totalPlayers >= 40 && Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_INFINITEMATCHMAKINGTIMEOUT) == MATCHMAKINGTIMEOUT_INFINITE;
}

static void ApplyMatchmakingTimeoutPatch() {
    sMatchmakingTimeoutMs = IsInfiniteMatchmakingEnabled() || Comp::IsActive() ? 0x7fff : 0x4e20;
}

asmFunc LoadMatchmakingTimeout() {
    ASM(
        nofralloc;
        lis r6, sMatchmakingTimeoutMs @ha;
        lwz r6, sMatchmakingTimeoutMs @l(r6);
        blr;
    )
}

typedef int (*DWCSetupGameServer_t)(int maxPlayers, void *callback, void *callbackParam, void *option0, void *option1, void *playerValidCallback, void *playerUserData, void *userData);
static const DWCSetupGameServer_t DWCSetupGameServer = (DWCSetupGameServer_t)kmRuntimeAddr(0x800d1984);

static int PreventInfiniteMatchmakingRoomCreation(int maxPlayers, void *callback, void *callbackParam, void *option0, void *option1, void *playerValidCallback, void *playerUserData, void *userData) {
    if ((IsInfiniteMatchmakingEnabled() || Comp::rejoinGroupId != 0) && IsPublicRoom()) {
        return 0;
    }

    return DWCSetupGameServer(maxPlayers, callback, callbackParam, option0, option1, playerValidCallback, playerUserData, userData);
}
kmCall(0x806577a4, PreventInfiniteMatchmakingRoomCreation);
kmCall(0x80659100, PreventInfiniteMatchmakingRoomCreation);
kmCall(0x80659608, PreventInfiniteMatchmakingRoomCreation);

typedef int (*SBServerGetIntValueA_t)(void *server, const char *key, int defaultValue);
static const SBServerGetIntValueA_t SBServerGetIntValueA = (SBServerGetIntValueA_t)kmRuntimeAddr(0x8011d2b0);

typedef void (*SBServerSetIntValueA_t)(void *server, const char *key, int value);
static const SBServerSetIntValueA_t SBServerSetIntValueA = (SBServerSetIntValueA_t)kmRuntimeAddr(0x8011d1e4);

typedef int (*ServerBrowserCountA_t)(void *sb);
static const ServerBrowserCountA_t ServerBrowserCountA = (ServerBrowserCountA_t)kmRuntimeAddr(0x8011e488);

typedef void *(*ServerBrowserGetServerAtIndexA_t)(void *sb, int index);
static const ServerBrowserGetServerAtIndexA_t ServerBrowserGetServerAtIndexA = (ServerBrowserGetServerAtIndexA_t)kmRuntimeAddr(0x8011e480);

typedef void (*ServerBrowserSortA_t)(void *sb, bool ascending, const char *sortKey, int sortType);
static const ServerBrowserSortA_t ServerBrowserSortA = (ServerBrowserSortA_t)kmRuntimeAddr(0x8011e490);

typedef void (*ServerBrowserRemoveServerA_t)(void *sb, void *server);
static const ServerBrowserRemoveServerA_t ServerBrowserRemoveServerA = (ServerBrowserRemoveServerA_t)kmRuntimeAddr(0x8011e384);

static int GetRoomPlayerCount(void *server) {
    return SBServerGetIntValueA(server, "numplayers", -1) + 1;
}

// Hook DWCi_RandomizeServers to sort by VR proximity
kmRuntimeUse(0x8038630C);
void CustomRandomizeServers() {
    // dwcControl lives at r13 - 0x68f4.
    void *dwcControl = *(void **)kmRuntimeAddr(0x8038630C);
    if (!dwcControl)
        return;

    void *sb = *(void **)((u8 *)dwcControl + 0x6dc);
    if (!sb)
        return;

    int count = ServerBrowserCountA(sb);
    const bool isComp = Comp::IsActive();
    if (isComp && Comp::rejoinGroupId != 0) {
        void *room = nullptr;
        bool ambiguous = false;
        for (int i = 0; i < count; ++i) {
            void *const server = ServerBrowserGetServerAtIndexA(sb, i);
            if (!server)
                continue;
            const u32 groupId = SBServerGetIntValueA(server, "dwc_groupid", 0);
            const u32 hostPid = SBServerGetIntValueA(server, "dwc_pid", 0);
            if (groupId == Comp::rejoinGroupId) {
                room = server;
                ambiguous = false;
                break;
            }
            if (Comp::IsMigratedRoom(hostPid, SBServerGetIntValueA(server, "em_lobby", 0))) {
                ambiguous = room != nullptr;
                room = server;
            }
        }
        if (ambiguous)
            room = nullptr;
        const bool suspended = room != nullptr && SBServerGetIntValueA(room, "dwc_suspend", 0) != 0;
        if (++Comp::rejoinAttempts <= 5) {
            for (int i = count - 1; i >= 0; --i) {
                void *const server = ServerBrowserGetServerAtIndexA(sb, i);
                if (server && (server != room || suspended))
                    ServerBrowserRemoveServerA(sb, server);
            }
            return;
        }
        Comp::rejoinGroupId = 0;
    }
    if (count <= 0)
        return;

    const bool isInfiniteMatchmakingEnabled = IsInfiniteMatchmakingEnabled() && !isComp;
    const bool isBattle = IsPublicBattleRoom();
    const RKSYS::LicenseMgr &license = RKSYS::Mgr::sInstance->licenses[RKSYS::Mgr::sInstance->curLicenseId];
    const int playerRating = isComp ? CompRating::GetRating(Comp::GetRatingMode()) : isBattle ? license.br.points : license.vr.points;
    const char *const ratingKey = isComp ? Comp::matchKeys[Comp::GetRatingMode()] : isBattle ? "eb" : "ev";
    const int maximumRoomVR = playerRating + 40000;  // 40,000 VR
    // Preserve the high-VR rooms only when no otherwise eligible room exists.
    bool hasRoomWithinVRLimit = isBattle || isComp;

    for (int i = 0; i < count && !hasRoomWithinVRLimit; ++i) {
        void *const server = ServerBrowserGetServerAtIndexA(sb, i);
        if (!server)
            continue;

        const int roomPlayerCount = GetRoomPlayerCount(server);
        const bool isPreviousRoom = sPreviousRoomGroupId != 0 && SBServerGetIntValueA(server, "dwc_groupid", 0) == (int)sPreviousRoomGroupId;
        const bool isEligibleRoom = roomPlayerCount < 12 && !isPreviousRoom && (!isInfiniteMatchmakingEnabled || roomPlayerCount >= 6);
        if (isEligibleRoom && SBServerGetIntValueA(server, ratingKey, 0) <= maximumRoomVR) {
            hasRoomWithinVRLimit = true;
        }
    }

    for (int i = count - 1; i >= 0; --i) {
        void *const server = ServerBrowserGetServerAtIndexA(sb, i);
        if (!server)
            continue;

        const int roomPlayerCount = GetRoomPlayerCount(server);
        // Do not let the DWC fallback try a full room. Infinite matchmaking also
        // excludes small rooms, so an empty browser causes another search rather
        // than a new-room attempt.
        const int roomRating = SBServerGetIntValueA(server, ratingKey, 0);
        if (roomPlayerCount >= 12 || (sPreviousRoomGroupId != 0 && SBServerGetIntValueA(server, "dwc_groupid", 0) == (int)sPreviousRoomGroupId)
          || (!isBattle && !isComp && hasRoomWithinVRLimit && roomRating > maximumRoomVR) || (isInfiniteMatchmakingEnabled && roomPlayerCount < 6)
          || (isComp && SBServerGetIntValueA(server, "em_lobby", 0) != 0)) {
            ServerBrowserRemoveServerA(sb, server);
        }
    }

    count = ServerBrowserCountA(sb);
    for (int i = 0; i < count; ++i) {
        void *const server = ServerBrowserGetServerAtIndexA(sb, i);
        if (!server)
            continue;

        int ratingDifference = playerRating - SBServerGetIntValueA(server, ratingKey, 0);
        if (ratingDifference < 0)
            ratingDifference = -ratingDifference;

        // The browser has no pre-join latency/NAT measurement. Keep VR decisively
        // primary and use a fuller room only as a small continuity tiebreaker.
        const int eval = ratingDifference * 32 - GetRoomPlayerCount(server);
        SBServerSetIntValueA(server, "dwc_eval", eval);
    }
    ServerBrowserSortA(sb, true, "dwc_eval", 0);

    if (isInfiniteMatchmakingEnabled) {
        // Once VR-ranked, retain only the three closest eligible rooms. Subsequent
        // retries receive this same constrained set and never use random fallback.
        for (int i = ServerBrowserCountA(sb) - 1; i >= 3; --i) {
            void *const server = ServerBrowserGetServerAtIndexA(sb, i);
            if (server)
                ServerBrowserRemoveServerA(sb, server);
        }
    }
}
kmBranch(0x800e4ad0, CustomRandomizeServers);

static void UpdateMatchmakingInfos(RKNet::Controller *self) {
    self->UpdateSubsAndVR();
    // The native update copies the 16-bit USER values into the QR2 keys.
    if (RKNet::USERHandler::sInstance->isInitialized) {
        const RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
        const RKSYS::LicenseMgr &license = save.licenses[save.curLicenseId];
        self->vr = license.vr.points;
        self->br = license.br.points;
    }
    RememberPreviousPublicRoomGroupId(self);
}
kmCall(0x80657990, UpdateMatchmakingInfos);

static u8 AddMatchKeys(u8 keyId, const char *keyString, const int *valueSrc) {
    const u8 ret = DWC::AddMatchKeyInt(keyId, keyString, valueSrc);
    for (u32 mode = 0; mode < CompRating::MODE_COUNT; ++mode) {
        Comp::matchRatings[mode] = CompRating::GetRating(static_cast<CompRating::Mode>(mode));
        DWC::AddMatchKeyInt(0x68 + mode, Comp::matchKeys[mode], &Comp::matchRatings[mode]);
    }
    DWC::AddMatchKeyInt(0x6b, "em_lobby", &Comp::lobbyActive);
    return ret;
}
kmCall(0x80659544, AddMatchKeys);

static int FormatRatingSearch(char *dest, u32 size, const char *format, const char *key) {
    return snprintf(dest, size, format, key, 1, key, static_cast<int>(RRRating::maxRating));
}
kmCall(0x80659374, FormatRatingSearch);
kmCall(0x80659454, FormatRatingSearch);

kmWrite32(0x8065929c, 0x480000b0);
kmWrite32(0x8065937c, 0x480000b0);

// Reset when starting ConnectToAnyoneAsync
static void OnConnectToAnyoneAsync(RKNet::Controller *self) {
    ApplyMatchmakingTimeoutPatch();
    if (System::sInstance->netMgr.region != Comp::rejoinRegion)
        Comp::rejoinGroupId = 0;
    RememberPreviousPublicRoomGroupId(self);
    self->ConnectToAnybodyAsync();
}
kmCall(0x806590b4, OnConnectToAnyoneAsync);

kmCall(0x800d6c94, LoadMatchmakingTimeout);
kmCall(0x800d6ee4, LoadMatchmakingTimeout);

}  // namespace Network
}  // namespace Pulsar
