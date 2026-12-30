#include <UI/VRLeaderboard/VRLeaderboard.hpp>
#include <Network/Json.hpp>
#include <Network/Ranking.hpp>
#include <Network/Tag/Tag.hpp>
#include <Network/NHTTPHelper.hpp>
#include <UI/UI.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>
#include <MarioKartWii/Audio/RSARPlayer.hpp>
#include <MarioKartWii/File/BMG.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <MarioKartWii/RKSYS/LicenseMgr.hpp>
#include <MarioKartWii/System/Identifiers.hpp>
#include <MarioKartWii/Mii/Mii.hpp>
#include <core/RK/RKSystem.hpp>
#include <core/egg/mem/Heap.hpp>
#include <core/rvl/DWC/DWCAccount.hpp>
#include <core/rvl/NHTTP/NHTTP.hpp>
#include <core/rvl/DWC/NHTTP.hpp>
#include <core/rvl/OS/OS.hpp>
#include <core/nw4r/lyt/TextBox.hpp>
#include <include/c_stdio.h>
#include <include/c_string.h>
#include <hooks.hpp>
#include <Settings/Settings.hpp>
#include <Settings/SettingsParam.hpp>

kmWrite32(0x800c9980, 0x4800000c);  // b 0x800c998c

namespace Pulsar {
namespace UI {

struct VRLeaderboardText {
    const wchar_t *loading;
    const wchar_t *error;
};

static const VRLeaderboardText &GetVRLeaderboardText() {
    static const VRLeaderboardText texts[] = {
        {L"Loading...", L"Load failed."},
        {L"読込中...", L"読込失敗。"},
        {L"Chargement...", L"Échec du chargement."},
        {L"Laden...", L"Laden fehlgeschlagen."},
        {L"Laden...", L"Laden mislukt."},
        {L"Cargando...", L"Error al cargar."},
        {L"Cargando...", L"Error al cargar."},
        {L"Ladataan...", L"Lataus epäonnistui."},
        {L"Caricamento...", L"Caricamento fallito."},
        {L"불러오는 중...", L"불러오기 실패"},
        {L"Загрузка...", L"Сбой загрузки."},
        {L"Yükleniyor...", L"Yükleme hatası."},
        {L"Načítání...", L"Načtení selhalo."},
    };

    u32 idx = static_cast<u32>(Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_LANGUAGE));
    if (idx >= (sizeof(texts) / sizeof(texts[0])))
        idx = LANGUAGE_ENGLISH;
    return texts[idx];
}

static void BMGHolderLoadWithFallback(BMGHolder *self, const char *name) {
    if (self == nullptr)
        return;

    self->bmgFile = nullptr;
    self->info = nullptr;
    self->data = nullptr;
    self->str1Block = nullptr;
    self->messageIds = nullptr;

    if (name == nullptr)
        return;
    ArchiveMgr *archiveMgr = ArchiveMgr::sInstance;
    if (archiveMgr == nullptr)
        return;

    char path[96];
    snprintf(path, sizeof(path), "message/%s.bmg", name);

    void *file = archiveMgr->GetFile(ARCHIVE_HOLDER_UI, path, nullptr);
    if (file == nullptr) {
        file = archiveMgr->GetFile(ARCHIVE_HOLDER_UI, "message/Common.bmg", nullptr);
    }
    if (file == nullptr)
        return;

    self->Init(*reinterpret_cast<const BMGHeader *>(file));
}
kmBranch(0x805f8b90, BMGHolderLoadWithFallback);

VRLeaderboardPage::FetchState VRLeaderboardPage::s_fetchState = VRLeaderboardPage::FETCH_PENDING;
VRLeaderboardPage::Entry *VRLeaderboardPage::s_entries = nullptr;
int VRLeaderboardPage::s_entryCount = 0;
u32 VRLeaderboardPage::s_apiPage = 0;
u64 VRLeaderboardPage::s_ownFriendCode = 0;
u32 VRLeaderboardPage::s_scanPid = 0;
u32 VRLeaderboardPage::s_entrySoundCount = 0;
u32 VRLeaderboardPage::s_requestGeneration = 0;
bool VRLeaderboardPage::s_requestInFlight = false;
u64 VRLeaderboardPage::s_requestStartTime = 0;
void *VRLeaderboardPage::s_requestWorkBuf = nullptr;
char VRLeaderboardPage::s_requestUrl[64];

static void SetRowText(LayoutUIControl &row, const char *paneName, const wchar_t *text) {
    if (row.layout.GetPaneByName(paneName) == nullptr)
        return;
    Text::Info info;
    info.strings[0] = const_cast<wchar_t *>(text);
    row.SetTextBoxMessage(paneName, UI::BMG_TEXT, &info);
}

static void SetRowIcon(LayoutUIControl &row, bool visible) {
    if (row.layout.GetPaneByName("chara_icon") != nullptr)
        row.SetPaneVisibility("chara_icon", visible);
    if (row.layout.GetPaneByName("chara_icon_sha") != nullptr)
        row.SetPaneVisibility("chara_icon_sha", visible);
}

static void SetRowColor(LayoutUIControl &row, const nw4r::ut::Color &color) {
    static const char *textBoxNames[] = {"player_name", "position", "total_score", "total_point"};
    for (int i = 0; i < 4; ++i) {
        nw4r::lyt::TextBox *textBox = reinterpret_cast<nw4r::lyt::TextBox *>(row.layout.GetPaneByName(textBoxNames[i]));
        if (textBox != nullptr) {
            textBox->color1[0] = color;
            textBox->color1[1] = color;
        }
    }
}

static void ClearRow(LayoutUIControl &row, const wchar_t *text) {
    SetRowText(row, "player_name", text);
    SetRowText(row, "position", L"");
    SetRowText(row, "total_score", L"");
    SetRowText(row, "total_point", L"");
    SetRowColor(row, nw4r::ut::Color(255, 255, 255, 255));
    SetRowIcon(row, false);
}

static void DecodeBase64(const char *in, u8 *out, u32 outCap) {
    u32 bits = 0;
    u32 bitCount = 0;
    u32 outLen = 0;
    for (; *in != '\0' && *in != '=' && outLen < outCap; ++in) {
        const char c = *in;
        u32 v;
        if (c >= 'A' && c <= 'Z')
            v = c - 'A';
        else if (c >= 'a' && c <= 'z')
            v = c - 'a' + 26;
        else if (c >= '0' && c <= '9')
            v = c - '0' + 52;
        else if (c == '+')
            v = 62;
        else if (c == '/')
            v = 63;
        else
            continue;

        bits = (bits << 6) | v;
        bitCount += 6;
        if (bitCount >= 8) {
            bitCount -= 8;
            out[outLen++] = static_cast<u8>(bits >> bitCount);
        }
    }
}

void VRLeaderboardPage::CopyMiiName(Entry &entry) {
    u32 i = 0;
    for (; i < 10 && entry.miiData.miiName[i] != 0; ++i) entry.name[i] = entry.miiData.miiName[i];
    entry.name[i] = L'\0';
}

int VRLeaderboardPage::ParseResponse(const char *json) {
    Network::Json::Value array;
    if (!Network::Json::FindArray(json, array))
        return 0;

    RKSYS::Mgr *rksysMgr = RKSYS::Mgr::sInstance;
    int count = 0;
    const char *cursor = nullptr;
    Network::Json::Value object;
    while (count < kMaxEntries && Network::Json::Next(array, cursor, object)) {
        if (object.start >= object.end || *object.start != '{')
            continue;

        Entry &entry = s_entries[count];
        memset(&entry, 0, sizeof(Entry));

        Network::Json::Get(object, "vr", entry.vr);
        Network::Json::Get(object, "rank", entry.rank);

        // The friend code may come as a number or as a "XXXX-XXXX-XXXX" string
        Network::Json::Value friendCode;
        if (Network::Json::Find(object, "friendCode", friendCode) || Network::Json::Find(object, "friend_code", friendCode)) {
            char fcStr[32];
            if (Network::Json::GetString(friendCode, fcStr, sizeof(fcStr))) {
                for (const char *fc = fcStr; *fc != '\0'; ++fc) {
                    if (*fc >= '0' && *fc <= '9')
                        entry.friendCode = entry.friendCode * 10 + (*fc - '0');
                }
            } else {
                Network::Json::GetU64(friendCode, entry.friendCode);
            }
        }

        if (s_scanPid) {
            ++count;
            continue;
        }

        char miiB64[192];
        if (Network::Json::Get(object, "miiData", miiB64, sizeof(miiB64))) {
            DecodeBase64(miiB64, reinterpret_cast<u8 *>(&entry.miiData), sizeof(entry.miiData));
            CopyMiiName(entry);
        }
        if (entry.name[0] == L'\0')
            Network::Json::Get(object, "name", entry.name, sizeof(entry.name) / sizeof(entry.name[0]));

        // Show the local Mii as it is now, not whatever the server last saw
        if (s_ownFriendCode != 0 && entry.friendCode == s_ownFriendCode) {
            Mii::ComputeRFLStoreData(entry.miiData, &rksysMgr->licenses[rksysMgr->curLicenseId].createID);
            CopyMiiName(entry);
        }

        if (entry.name[0] != L'\0')
            ++count;
    }
    return count;
}

void VRLeaderboardPage::OnLeaderboardReceived(s32 result, void *response, void *userdata) {
    Network::FinishNHTTPRequest();

    if (reinterpret_cast<u32>(userdata) != s_requestGeneration) {
        if (response != nullptr)
            NHTTPDestroyResponse(response);
        s_requestInFlight = false;
        return;
    }

    // Copy the body into a null-terminated buffer for the JSON parser
    char *json = nullptr;
    if (response != nullptr) {
        char *body = nullptr;
        const int bodyLen = NHTTP::GetBodyAll(reinterpret_cast<NHTTP::Res *>(response), &body);
        if (result == 0 && body != nullptr && bodyLen > 0)
            json = reinterpret_cast<char *>(Network::NHTTPAlloc(bodyLen + 1, 4));
        if (json != nullptr) {
            memcpy(json, body, bodyLen);
            json[bodyLen] = '\0';
        }
        NHTTPDestroyResponse(response);
    }

    s_entryCount = json != nullptr ? ParseResponse(json) : 0;
    Network::NHTTPFree(json);
    s_fetchState = s_entryCount > 0 ? FETCH_RECEIVED : FETCH_FAILED;
    s_requestInFlight = false;
}

void VRLeaderboardPage::StartFetch(u32 apiPage) {
    s_fetchState = FETCH_FAILED;
    if (s_entries == nullptr || !Network::PrepareNHTTPRequest())
        return;

    if (s_requestWorkBuf == nullptr) {
        s_requestWorkBuf = Network::NHTTPAlloc(kWorkBufSize, 0x20);
        if (s_requestWorkBuf == nullptr)
            return;
    }
    memset(s_requestWorkBuf, 0, kWorkBufSize);

    snprintf(s_requestUrl, sizeof(s_requestUrl), "http://rwfc.net/api/leaderboard/in-game?page=%u", apiPage + 1);
    void *request = NHTTPCreateRequest(s_requestUrl, 0, s_requestWorkBuf, kWorkBufSize, reinterpret_cast<void *>(&OnLeaderboardReceived), reinterpret_cast<void *>(s_requestGeneration));
    if (request == nullptr)
        return;

    s_apiPage = apiPage;
    s_fetchState = FETCH_REQUESTING;
    s_requestInFlight = true;
    s_requestStartTime = OS::GetTime();
    if (NHTTPSendRequestAsync(request) < 0) {
        s_requestInFlight = false;
        s_fetchState = FETCH_FAILED;
        return;
    }
    Network::MarkNHTTPRequestActive();
}

VRLeaderboardPage::VRLeaderboardPage() {
    nextPageId = PAGE_NONE;
    curPage = 0;

    onBackButtonClickHandler.subject = this;
    onBackButtonClickHandler.ptmf = &VRLeaderboardPage::OnBackButtonClick;
    onBackPressHandler.subject = this;
    onBackPressHandler.ptmf = &VRLeaderboardPage::OnBackPress;

    titleText = new CtrlMenuPageTitleText;
    bottomText = new CtrlMenuInstructionText;
    backButton = new CtrlMenuBackButton;
    for (int i = 0; i < kRowsPerPage; ++i) {
        rows[i] = new LayoutUIControl;
    }
    miiGroup = new MiiGroup;
    controlsManipulatorManager = new ControlsManipulatorManager;

    controlsManipulatorManager->Init(1, false);
    this->SetManipulatorManager(*controlsManipulatorManager);
    controlsManipulatorManager->SetGlobalHandler(BACK_PRESS, onBackPressHandler, false, false);
}

VRLeaderboardPage::~VRLeaderboardPage() {
    delete titleText;
    delete bottomText;
    delete backButton;
    for (int i = 0; i < kRowsPerPage; ++i) {
        delete rows[i];
    }
    delete miiGroup;
    delete controlsManipulatorManager;
}

PageId VRLeaderboardPage::GetNextPage() const {
    return this->nextPageId;
}

void VRLeaderboardPage::OnInit() {
    this->InitControlGroup(3 + kRowsPerPage);

    miiGroup->Init(kRowsPerPage, 0x4, nullptr);

    this->AddControl(0, *titleText, 0);
    titleText->Load(0);

    this->AddControl(1, *bottomText, 0);
    bottomText->Load();

    this->AddControl(2, *backButton, 0);
    backButton->Load(UI::buttonFolder, "Back", "ButtonBack", 1, 0, false);
    backButton->SetOnClickHandler(onBackButtonClickHandler, 0);

    static const char *noAnims[] = {nullptr};
    for (int i = 0; i < kRowsPerPage; ++i) {
        this->AddControl(3 + i, *rows[i], 0);

        ControlLoader loader(rows[i]);
        char variant[8];
        snprintf(variant, sizeof(variant), "rank%d", i + 1);
        loader.Load("result", "ResultVS", variant, noAnims);

        if (rows[i]->layout.GetPaneByName("handle_text") != nullptr)
            rows[i]->SetPaneVisibility("handle_text", false);
        if (rows[i]->layout.GetPaneByName("time") != nullptr)
            rows[i]->SetPaneVisibility("time", false);
    }
}

u32 VRLeaderboardPage::FindPlacement() {
    for (int i = 0; i < s_entryCount; ++i) {
        if (s_ownFriendCode && s_entries[i].friendCode == s_ownFriendCode)
            return s_entries[i].rank;
    }
    return 0;
}

void VRLeaderboardPage::CheckPlacement() {
    if (!Tag::placementTag || s_entries || s_requestInFlight)
        return;
    s_scanPid = Ranking::GetCurrentLicensePID();
    if (!s_scanPid)
        return;
    RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    s_ownFriendCode = DWC::CreateFriendKey(&save.licenses[save.curLicenseId].dwcAccUserData);
    s_entries = new (RKSystem::mInstance.EGGSystem, 0x20) Entry[kMaxEntries];
    StartFetch(kPageCount / kPagesPerAPIFetch - 1);
}

void VRLeaderboardPage::UpdatePlacement() {
    if (!s_scanPid || s_requestInFlight)
        return;
    if (s_scanPid == Ranking::GetCurrentLicensePID() && s_fetchState == FETCH_RECEIVED) {
        const u32 rank = FindPlacement();
        if (rank) {
            Tag::Refresh(rank);
        } else if (s_apiPage) {
            // Start at the cutoff so most players only need one request. Include ties across pages.
            const RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
            if (save.licenses[save.curLicenseId].vr.points >= s_entries[0].vr) {
                StartFetch(s_apiPage - 1);
                return;
            }
        }
    }
    s_scanPid = 0;
    delete[] s_entries;
    s_entries = nullptr;
}

void VRLeaderboardPage::OnActivate() {
    s_scanPid = 0;
    this->nextPageId = PAGE_NONE;
    this->curPage = 0;

    RKSYS::Mgr *rksysMgr = RKSYS::Mgr::sInstance;
    s_ownFriendCode = 0;
    if (rksysMgr->curLicenseId >= 0 && rksysMgr->curLicenseId < 4)
        s_ownFriendCode = DWC::CreateFriendKey(&rksysMgr->licenses[rksysMgr->curLicenseId].dwcAccUserData);

    if (s_entries == nullptr)
        s_entries = new (RKSystem::mInstance.EGGSystem, 0x20) Entry[kMaxEntries];

    this->PlaySound(SOUND_ID_BUTTON_SELECT, -1);
    RequestCurPage();
}

void VRLeaderboardPage::OnDeactivate() {
    ++s_requestGeneration;
    delete[] s_entries;
    s_entries = nullptr;
}

void VRLeaderboardPage::BeforeEntranceAnimations() {
    this->nextPageId = PAGE_NONE;
    backButton->SelectInitial(0);
}

void VRLeaderboardPage::OnUpdate() {
    if (s_fetchState == FETCH_PENDING && !s_requestInFlight)
        StartFetch(curPage / kPagesPerAPIFetch);

    if ((s_fetchState == FETCH_PENDING || s_fetchState == FETCH_REQUESTING) && OS::TicksToMilliseconds(OS::GetTime() - s_requestStartTime) > kRequestTimeoutMs) {
        ++s_requestGeneration;
        s_fetchState = FETCH_FAILED;
    }

    if (s_fetchState == FETCH_RECEIVED) {
        const u32 rank = FindPlacement();
        if (rank)
            Tag::Refresh(rank);
        ShowResults();
        s_entrySoundCount = 0;
        s_fetchState = FETCH_SHOWN;
    } else if (s_fetchState == FETCH_FAILED) {
        ShowMessage(GetVRLeaderboardText().error, L"----");
        s_fetchState = FETCH_ERROR_SHOWN;
    }

    if (s_fetchState != FETCH_SHOWN)
        return;

    if (s_entrySoundCount < kRowsPerPage && this->curStateDuration >= s_entrySoundCount * 2) {
        Audio::RSARPlayer::PlaySoundById(SOUND_ID_SMALL_HIGH_NOTE, 0, this);
        ++s_entrySoundCount;
    }

    const Input::RealControllerHolder *controllerHolder = SectionMgr::sInstance->pad.padInfos[0].controllerHolder;
    if (controllerHolder == nullptr || controllerHolder->curController == nullptr)
        return;

    const u16 newInputs = controllerHolder->inputStates[0].buttonRaw & ~controllerHolder->inputStates[1].buttonRaw;
    u16 leftButton;
    u16 rightButton;
    switch (controllerHolder->curController->GetType()) {
        case CLASSIC:
            leftButton = WPAD::WPAD_CL_TRIGGER_L | WPAD::WPAD_CL_BUTTON_LEFT;
            rightButton = WPAD::WPAD_CL_TRIGGER_R | WPAD::WPAD_CL_BUTTON_RIGHT;
            break;
        case WHEEL:
            leftButton = WPAD::WPAD_BUTTON_UP;
            rightButton = WPAD::WPAD_BUTTON_DOWN;
            break;
        case NUNCHUCK:
            leftButton = WPAD::WPAD_BUTTON_LEFT;
            rightButton = WPAD::WPAD_BUTTON_RIGHT;
            break;
        default:
            leftButton = PAD::PAD_BUTTON_L | PAD::PAD_BUTTON_LEFT;
            rightButton = PAD::PAD_BUTTON_R | PAD::PAD_BUTTON_RIGHT;
            break;
    }

    if ((newInputs & leftButton) != 0 && curPage > 0) {
        --curPage;
        this->PlaySound(SOUND_ID_LEFT_ARROW_PRESS, -1);
    } else if ((newInputs & rightButton) != 0 && curPage + 1 < kPageCount) {
        ++curPage;
        this->PlaySound(SOUND_ID_RIGHT_ARROW_PRESS, -1);
    } else {
        return;
    }

    if (curPage / kPagesPerAPIFetch == s_apiPage)
        ShowResults();
    else
        RequestCurPage();
}

void VRLeaderboardPage::OnBackPress(u32 /*hudSlotId*/) {
    this->nextPageId = PAGE_WFC_MAIN;
    this->EndStateAnimated(1, 0.0f);
}

void VRLeaderboardPage::OnBackButtonClick(PushButton &button, u32 /*hudSlotId*/) {
    this->nextPageId = PAGE_WFC_MAIN;
    this->EndStateAnimated(1, button.GetAnimationFrameSize());
}

void VRLeaderboardPage::RequestCurPage() {
    ++s_requestGeneration;
    s_fetchState = FETCH_PENDING;
    const wchar_t *loading = GetVRLeaderboardText().loading;
    ShowMessage(loading, loading);
}

void VRLeaderboardPage::ShowMessage(const wchar_t *bottomMessage, const wchar_t *rowMessage) {
    Text::Info info;
    info.strings[0] = const_cast<wchar_t *>(bottomMessage);
    bottomText->SetMessage(UI::BMG_TEXT, &info);

    for (int i = 0; i < kRowsPerPage; ++i) {
        ClearRow(*rows[i], rowMessage);
    }
}

void VRLeaderboardPage::ShowResults() {
    RKSYS::Mgr *rksysMgr = RKSYS::Mgr::sInstance;
    const int base = (curPage % kPagesPerAPIFetch) * kRowsPerPage;
    for (int i = 0; i < kRowsPerPage; ++i) {
        LayoutUIControl &row = *rows[i];
        if (base + i >= s_entryCount) {
            ClearRow(row, L"----");
            continue;
        }

        Entry &entry = s_entries[base + i];
        const u32 rank = entry.rank != 0 ? entry.rank : curPage * kRowsPerPage + i + 1;
        wchar_t positionText[12];
        swprintf(positionText, sizeof(positionText) / sizeof(positionText[0]), L"#%u", rank);
        wchar_t vrText[12];
        swprintf(vrText, sizeof(vrText) / sizeof(vrText[0]), L"%u", entry.vr);

        SetRowText(row, "player_name", entry.name);
        SetRowText(row, "position", positionText);
        SetRowText(row, "total_score", vrText);
        SetRowText(row, "total_point", L"VR");

        bool isFriend = false;
        if (entry.friendCode != 0 && rksysMgr->curLicenseId < 4) {
            RKSYS::LicenseFriends &friends = rksysMgr->licenses[rksysMgr->curLicenseId].GetFriends();
            for (int j = 0; j < 30; ++j) {
                if (friends.friends[j].friendCode == entry.friendCode)
                    isFriend = true;
            }
        }
        if (s_ownFriendCode != 0 && entry.friendCode == s_ownFriendCode)
            SetRowColor(row, nw4r::ut::Color(255, 215, 0, 255));
        else if (isFriend)
            SetRowColor(row, nw4r::ut::Color(0, 255, 0, 255));
        else
            SetRowColor(row, nw4r::ut::Color(255, 255, 255, 255));

        miiGroup->LoadMii(i, &entry.miiData);
        row.SetMiiPane("chara_icon", *miiGroup, i, 2);
        row.SetMiiPane("chara_icon_sha", *miiGroup, i, 2);
        SetRowIcon(row, true);
    }

    wchar_t pageText[16];
    swprintf(pageText, sizeof(pageText) / sizeof(pageText[0]), L"< %d/%d >", curPage + 1, kPageCount);
    Text::Info info;
    info.strings[0] = pageText;
    bottomText->SetMessage(UI::BMG_TEXT, &info);
}

}  // namespace UI
}  // namespace Pulsar
