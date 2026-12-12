#include <UI/PlayerCount.hpp>
#include <Settings/Settings.hpp>
#include <Network/Json.hpp>
#include <Network/NHTTPHelper.hpp>
#include <core/rvl/DWC/NHTTP.hpp>
#include <core/rvl/NHTTP/NHTTP.hpp>
#include <Network/Comp/CompLobby.hpp>

typedef void *ServerBrowser;

extern "C" int ServerBrowserLimitUpdateA(ServerBrowser sb, bool async, bool disconnectOnComplete, const unsigned char *basicFields, int numBasicFields, const char *serverFilter, int maxServers);
extern "C" void ServerBrowserFree(ServerBrowser sb);

extern "C" void qr2_register_keyA(int keyid, const char *key);

extern "C" int DWCi_QR2Startup(u32 profileID);
extern "C" void DWC_SetReportLevel(u32 level);
static float hookLocalTimer = 0.0f;
static bool hasRKNetRequestFinished = true;
static bool playerCountRequestActive = false;
static bool nhttpStarted = false;
static void *playerCountWorkBuf = nullptr;
static const u32 playerCountWorkBufSize = 0x20000;
static const char playerCountUrl[] = "http://rwfc.net/api/wfc/mkw_stats";

static int RR_numPlayers150cc = 0;
static int RR_numPlayersCT = 0;
static int RR_numPlayersRT = 0;

static int RR_numPlayers200cc = 0;
static int RR_numPlayersOTT = 0;
static int RR_numPlayersIR = 0;

static int BT_numPlayersRegular = 0;
static int BT_numPlayersELIM = 0;

int PlayerCount::compRetro;
int PlayerCount::compCustom;
int PlayerCount::compVanilla;

static int RR_numPlayersRegular = 0;
static int RR_numPlayersOthers = 0;
static int RR_numPlayersTotal = 0;

void PlayerCount::GetNumbersMain(bool competitive, int &nRetro, int &nCT, int &nRT) {
    nRetro = competitive ? compRetro : RR_numPlayers150cc;
    nCT = competitive ? compCustom : RR_numPlayersCT;
    nRT = competitive ? compVanilla : RR_numPlayersRT;
}

void PlayerCount::GetNumbersOther(int &n200, int &nOtt, int &nIR) {
    n200 = RR_numPlayers200cc;
    nOtt = RR_numPlayersOTT;
    nIR = RR_numPlayersIR;
}

void PlayerCount::GetNumbersBT(int &nBattle, int &nBattleELIM) {
    nBattle = BT_numPlayersRegular;
    nBattleELIM = BT_numPlayersELIM;
}

void PlayerCount::GetNumbersRegular(int &nRegular) {
    nRegular = RR_numPlayersRegular;
}

void PlayerCount::GetNumbersTotal(int &nTotal) {
    nTotal = RR_numPlayersTotal;
}

void PlayerCount::GetNumbersOthers(int &nOthers) {
    nOthers = RR_numPlayersOthers;
}

static bool GetOnlineCount(const Pulsar::Network::Json::Value &root, const char *objectName, u32 &online) {
    Pulsar::Network::Json::Value object;
    return Pulsar::Network::Json::Find(root, objectName, object) && Pulsar::Network::Json::Get(object, "online", online);
}

static int GetRegionOnlineCount(const Pulsar::Network::Json::Value &root, const char *region) {
    u32 online = 0;
    GetOnlineCount(root, region, online);
    return static_cast<int>(online);
}

static bool ParsePlayerCountResponse(const char *json) {
    Pulsar::Network::Json::Value root;
    if (!Pulsar::Network::Json::Parse(json, root))
        return false;

    Pulsar::Network::Json::Value global;
    u32 totalPlayers = 0;
    if (!Pulsar::Network::Json::Find(root, "global", global) || !Pulsar::Network::Json::Get(global, "active", totalPlayers))
        return false;

    Pulsar::Network::Json::Value regions;
    if (!Pulsar::Network::Json::Find(root, "by_region", regions))
        return false;

    RR_numPlayers150cc = GetRegionOnlineCount(regions, "vs_10");
    RR_numPlayers200cc = GetRegionOnlineCount(regions, "vs_12");
    RR_numPlayersOTT = GetRegionOnlineCount(regions, "vs_11");
    RR_numPlayersIR = GetRegionOnlineCount(regions, "vs_13");
    RR_numPlayersCT = GetRegionOnlineCount(regions, "vs_20");
    RR_numPlayersRT = GetRegionOnlineCount(regions, "vs_21");
    RR_numPlayersRegular = GetRegionOnlineCount(regions, "vs");
    BT_numPlayersRegular = GetRegionOnlineCount(regions, "bt_14");
    BT_numPlayersELIM = GetRegionOnlineCount(regions, "bt_15");
    PlayerCount::compRetro = GetRegionOnlineCount(regions, "vs_22");
    PlayerCount::compCustom = GetRegionOnlineCount(regions, "vs_23");
    PlayerCount::compVanilla = GetRegionOnlineCount(regions, "vs_24");
    RR_numPlayersOthers = GetRegionOnlineCount(regions, "unknown");
    RR_numPlayersTotal = static_cast<int>(totalPlayers);
    return true;
}

static void OnPlayerCountReceived(s32 result, void *response, void *userdata) {
    Pulsar::Network::FinishNHTTPRequest();
    playerCountRequestActive = false;

    if (response == nullptr)
        return;
    if (result != 0) {
        NHTTPDestroyResponse(response);
        return;
    }

    char *body = nullptr;
    const int bodyLen = NHTTP::GetBodyAll(reinterpret_cast<NHTTP::Res *>(response), &body);
    if (body == nullptr || bodyLen <= 0) {
        NHTTPDestroyResponse(response);
        return;
    }

    const u32 responseBufSize = static_cast<u32>(bodyLen) + 1;
    char *responseBuf = reinterpret_cast<char *>(Pulsar::Network::NHTTPAlloc(responseBufSize, 4));
    if (responseBuf == nullptr) {
        NHTTPDestroyResponse(response);
        return;
    }

    memcpy(responseBuf, body, bodyLen);
    responseBuf[bodyLen] = '\0';
    NHTTPDestroyResponse(response);

    ParsePlayerCountResponse(responseBuf);
    Pulsar::Network::NHTTPFree(responseBuf);
}

static void StartPlayerCountRequest() {
    if (playerCountRequestActive)
        return;
    if (!Pulsar::Network::PreparePersistentNHTTPRequest(nhttpStarted))
        return;

    if (playerCountWorkBuf == nullptr) {
        playerCountWorkBuf = Pulsar::Network::NHTTPAlloc(playerCountWorkBufSize, 0x20);
        if (playerCountWorkBuf == nullptr)
            return;
    }
    memset(playerCountWorkBuf, 0, playerCountWorkBufSize);

    void *request = NHTTPCreateRequest(playerCountUrl, 0, playerCountWorkBuf, playerCountWorkBufSize, reinterpret_cast<void *>(&OnPlayerCountReceived), nullptr);
    if (request == nullptr)
        return;

    playerCountRequestActive = true;
    const s32 sendRet = NHTTPSendRequestAsync(request);
    if (sendRet < 0) {
        nhttpStarted = false;
        playerCountRequestActive = false;
        return;
    }

    Pulsar::Network::MarkNHTTPRequestActive();
}

bool hasQR2Initialized = false;
int RegisterMatchKeys(u32 id) {
    int res = DWCi_QR2Startup(id);

    qr2_register_keyA(0x32, "dwc_pid");
    qr2_register_keyA(0x33, "dwc_mtype");
    qr2_register_keyA(0x34, "dwc_mver");
    qr2_register_keyA(0x35, "dwc_eval");
    qr2_register_keyA(0x36, "dwc_groupid");
    qr2_register_keyA(0x37, "dwc_hoststate");
    qr2_register_keyA(0x38, "dwc_suspend");
    qr2_register_keyA(0x64, "rk");
    qr2_register_keyA(0x65, "ev");
    qr2_register_keyA(0x66, "eb");
    qr2_register_keyA(0x67, "p");
    for (u32 mode = 0; mode < Pulsar::CompRating::MODE_COUNT; ++mode) qr2_register_keyA(0x68 + mode, Pulsar::Comp::matchKeys[mode]);
    qr2_register_keyA(0x6b, "em_lobby");

    hasQR2Initialized = true;

    return res;
}
kmCall(0x800d0584, RegisterMatchKeys);
kmCall(0x800d413c, RegisterMatchKeys);
kmCall(0x800d5484, RegisterMatchKeys);
kmCall(0x800d56bc, RegisterMatchKeys);
kmCall(0x800d605c, RegisterMatchKeys);
kmCall(0x800d62c0, RegisterMatchKeys);

int SearchRooms(ServerBrowser sb, bool async, bool disconnectOnComplete, const unsigned char *basicFields, int numBasicFields, const char *serverFilter, int maxServers) {
    hasRKNetRequestFinished = false;

    unsigned char newFields[64];
    using PlayerCount::extraFields;
    int newNumFields = 0;

    if (basicFields && numBasicFields > 0) {
        newNumFields = numBasicFields;
        const int maxBasicFields = sizeof(newFields) - sizeof(extraFields);
        if (newNumFields > maxBasicFields)
            newNumFields = maxBasicFields;
        memcpy(newFields, basicFields, newNumFields);
    }

    for (u32 i = 0; i < sizeof(extraFields); ++i) {
        int field = 0;
        while (field < newNumFields && newFields[field] != extraFields[i]) ++field;
        if (field == newNumFields)
            newFields[newNumFields++] = extraFields[i];
    }

    char expandedFilter[0x100];
    const u32 groupId = Pulsar::Comp::IsActive() ? Pulsar::Comp::rejoinGroupId : 0;
    const char *suspend = nullptr;
    if (serverFilter && (groupId || Pulsar::Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_INFINITEMATCHMAKINGTIMEOUT) == Pulsar::MATCHMAKINGTIMEOUT_INFINITE))
        suspend = strstr(serverFilter, "dwc_suspend = 0");
    if (suspend && strstr(serverFilter, "dwc_hoststate") && strstr(serverFilter, "dwc_pid !=")) {
        char condition[64] = "(dwc_suspend = 0 or numplayers < 11)";
        if (groupId)
            snprintf(condition, sizeof(condition), "(dwc_groupid = %u or em_lobby = 1)", groupId);
        const int prefix = suspend - serverFilter;
        const char *suffix = suspend + sizeof("dwc_suspend = 0") - 1;
        const int length = snprintf(expandedFilter, sizeof(expandedFilter), "%.*s%s%s", prefix, serverFilter, condition, suffix);
        if (length > 0 && length < sizeof(expandedFilter))
            serverFilter = expandedFilter;
    }
    return ServerBrowserLimitUpdateA(sb, async, disconnectOnComplete, newFields, newNumFields, serverFilter, maxServers);
}
kmCall(0x800db908, SearchRooms);

void FreeBrowser(ServerBrowser sb) {
    hasRKNetRequestFinished = true;
    ServerBrowserFree(sb);
}
kmCall(0x800d1058, FreeBrowser);
kmCall(0x800d839c, FreeBrowser);
kmCall(0x800db46c, FreeBrowser);

void SetReportLevel(u32 level) {
#ifndef PROD
    DWC_SetReportLevel(0xffffffff);
#else
    DWC_SetReportLevel(level);
#endif
}
kmCall(0x80658be8, SetReportLevel);

void UpdatePlayerCount(Section *section) {
    section->UpdateLayers();

    hookLocalTimer += 1.0f / 60.0f;

    bool isConnectionIdle = RKNet::Controller::sInstance && RKNet::Controller::sInstance->GetConnectionState() == RKNet::CONNECTIONSTATE_IDLE;

    if (hasQR2Initialized && !playerCountRequestActive && hasRKNetRequestFinished && hookLocalTimer >= 5.0f && SectionMgr::sInstance->curSection->pages[Pages::Globe::id]
      && DWC::MatchControl::sInstance && isConnectionIdle) {
        hookLocalTimer = 0.0f;
        StartPlayerCountRequest();
    }
}
kmCall(0x80622514, UpdatePlayerCount);
