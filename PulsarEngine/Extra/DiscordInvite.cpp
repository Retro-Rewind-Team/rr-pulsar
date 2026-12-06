#include <Extra/DiscordInvite.hpp>
#include <Dolphin/DolphinIOS.hpp>
#include <IO/RRFriend.hpp>
#include <UI/UI.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/RKNet/FriendMgr.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <MarioKartWii/UI/FriendList.hpp>
#include <MarioKartWii/UI/Page/Other/FriendRoom.hpp>
#include <MarioKartWii/UI/Page/Other/Message.hpp>
#include <MarioKartWii/UI/Page/Other/WFCMenu.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <MarioKartWii/UI/Text/Text.hpp>
#include <core/rvl/DWC/DWCAccount.hpp>

namespace Discord {
namespace Invite {

// The invite secret is "rr1:<host friend code>:<room token>".

enum JoinState {
    JOIN_NONE,
    JOIN_PENDING,  // accepted, waiting to reach the WFC menu
    JOIN_SAVING_FRIEND,
    JOIN_SAVING_LICENSE,
    JOIN_WAITING_FOR_HOST,
};

static u32 frameCount = 0;
static u32 roomToken = 0;
static char offeredSecret[64] = "";

static JoinState joinState = JOIN_NONE;
static u64 joinFriendCode = 0;
static u32 joinFrames = 0;
static bool wentOnline = false;  // the main menu already sent this join online once

static s32 GetCurLicenseIdx() {
    if (RKSYS::Mgr::sInstance == nullptr)
        return -1;
    return static_cast<s16>(RKSYS::Mgr::sInstance->curLicenseId);
}

static bool IsMainMenuSection(SectionId sectionId) {
    return sectionId >= SECTION_MAIN_MENU_FROM_BOOT && sectionId <= SECTION_MAIN_MENU_FROM_LICENSE;
}

static bool IsWFCMenuSection(SectionId sectionId) {
    return sectionId == SECTION_P1_WIFI || sectionId == SECTION_P2_WIFI || sectionId == SECTION_P1_WIFI_FROM_FIND_FRIEND || sectionId == SECTION_P2_WIFI_FROM_FIND_FRIEND;
}

static bool IsInAnyRoom() {
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    return controller != nullptr && controller->roomType != RKNet::ROOMTYPE_NONE;
}

// A friend room we host that is still in the lobby and not full. Once the first race starts the game
// suspends matching for good, which withdraws the invite.
static bool IsHostingLobby(SectionId sectionId) {
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    if (!IsWFCMenuSection(sectionId) || controller == nullptr || controller->roomType != RKNet::ROOMTYPE_FROOM_HOST || controller->connectionState != RKNet::CONNECTIONSTATE_ROOM)
        return false;
    const RKNet::ControllerSub &sub = controller->subs[controller->currentSub];
    return !sub.matchingSuspended && sub.playerCount < 12;
}

static void UpdateHost(SectionId sectionId) {
    char partyId[64] = "";
    char secret[64] = "";
    const s32 licenseIdx = GetCurLicenseIdx();
    if (licenseIdx >= 0 && IsHostingLobby(sectionId)) {
        // A host alone in its room may not have a group id yet, so the room is told apart by when it opened.
        if (roomToken == 0)
            roomToken = frameCount;
        const u64 friendCode = DWC::CreateFriendKey(&RKSYS::Mgr::sInstance->licenses[licenseIdx].dwcAccUserData);
        // Printed as two halves so the format needs no 64-bit support.
        const u32 high = static_cast<u32>(friendCode / 100000000);
        const u32 low = static_cast<u32>(friendCode % 100000000);
        snprintf(secret, sizeof(secret), "rr1:%u%08u:%08x", high, low, roomToken);
        snprintf(partyId, sizeof(partyId), "rr:%u%08u:%08x", high, low, roomToken);
    } else {
        roomToken = 0;
    }

    if (strcmp(secret, offeredSecret) != 0 && Dolphin::SetDiscordJoin(partyId, secret)) {
        strcpy(offeredSecret, secret);
    }
}

static void FailJoin(Page &page, const wchar_t *message) {
    joinState = JOIN_NONE;
    Pages::MessageBoxTransparent *messageBox = SectionMgr::sInstance->curSection->Get<Pages::MessageBoxTransparent>();
    if (messageBox == nullptr)
        return;
    Text::Info info;
    info.strings[0] = const_cast<wchar_t *>(message);
    messageBox->Reset();
    messageBox->SetMessageWindowText(Pulsar::UI::BMG_TEXT, &info);
    page.AddPageLayer(PAGE_MESSAGE_BOX_TRANSPARENT, 0);
}

// The page the menu leaves to once it exits, for the idle WFC menus the join can start from.
static PageId *GetNextPage(Page &page) {
    switch (page.pageId) {
        case PAGE_WFC_MAIN:
            return &static_cast<Pages::WFCMainMenu &>(page).nextPageId;
        case PAGE_WFC_MODE_SELECT:
            return &static_cast<Pages::WFCModeSelect &>(page).nextPage;
        case PAGE_WFC_FRIENDS_MENU:
            return &static_cast<Pages::WFCFriendsMenu &>(page).nextPage;
        default:
            return nullptr;
    }
}

// Runs while a WFC menu is on top: registers the host like the Register Friend page, then joins its
// room like the friend roster's Join button.
static void UpdateJoin(Page &page) {
    PageId *nextPage = GetNextPage(page);
    Section *section = SectionMgr::sInstance->curSection;
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const RKNet::FriendMgr *friendMgr = RKNet::FriendMgr::sInstance;
    FriendList *friendList = section->friendList;
    if (nextPage == nullptr || GetCurLicenseIdx() < 0 || controller == nullptr || friendMgr == nullptr || friendList == nullptr || controller->connectionState != RKNet::CONNECTIONSTATE_IDLE)
        return;

    switch (joinState) {
        case JOIN_PENDING:
            if (static_cast<s32>(friendList->GetFriendIdx(joinFriendCode)) >= 0) {
                joinState = JOIN_WAITING_FOR_HOST;
                joinFrames = 0;
            } else if (friendMgr->GetFriendCodeLicenseIdx(joinFriendCode) >= 0) {
                joinState = JOIN_NONE;  // our own invite, or another license on this console
            } else if (!friendMgr->CheckFriendCode(joinFriendCode)) {
                FailJoin(page, L"This Discord invite is not valid.");
            } else if (static_cast<s32>(friendList->AddFriend(joinFriendCode)) < 0) {
                FailJoin(page, L"Your friend roster is full. Remove a friend to join this Discord invite.");
            } else {
                friendList->SaveToRKSYS();
                friendList->UpdateKeyController();
                joinState = JOIN_SAVING_FRIEND;
            }
            break;
        case JOIN_SAVING_FRIEND: {
            if (friendList->IsUpdated())
                break;
            // Like the Register Friend page: RRFriend keeps the friend tokens right after the FriendMgr.
            RKSYS::LicenseFriends &friends = RKSYS::Mgr::sInstance->licenses[GetCurLicenseIdx()].friends;
            const u8 *tokens = reinterpret_cast<const u8 *>(friendMgr) + Pulsar::RRFriend::tokenSnapshotOffset;
            Pulsar::RRFriend::SaveFriendTokens(friends.dwcFriends, reinterpret_cast<const DWC::AccFriendData *>(tokens), sizeof(friends.dwcFriends));
            SectionMgr::sInstance->rksysRequester->RequestSaveLicense();
            joinState = JOIN_SAVING_LICENSE;
            break;
        }
        case JOIN_SAVING_LICENSE:
            if (SectionMgr::sInstance->rksysRequester->CheckRequests())
                break;
            joinState = JOIN_WAITING_FOR_HOST;
            joinFrames = 0;
            break;
        case JOIN_WAITING_FOR_HOST: {
            // Looked up every time: the player may have removed the host and reused its slot meanwhile.
            const s32 hostIdx = static_cast<s32>(friendList->GetFriendIdx(joinFriendCode));
            Pages::FriendRoomWaiting *waiting = section->Get<Pages::FriendRoomWaiting>();
            if (hostIdx < 0 || waiting == nullptr) {
                joinState = JOIN_NONE;
            } else if (friendList->GetFriendStatus(hostIdx) == FRIENDLIST_STATUS_ROOM_HOST && !friendList->IsUpdated()) {
                // What the friend roster's Join button does for a friend hosting a room. Waits for the
                // friend data download to finish first, like the WFC connect flow does.
                joinState = JOIN_NONE;
                waiting->joinMode = 1;
                waiting->friendIdx = hostIdx;
                *nextPage = PAGE_FRIEND_ROOM_WAITING;
                page.EndStateAnimated(0, 0.0f);
            } else if (joinFrames > 60 * 60) {
                FailJoin(page, L"Could not join this Discord invite. The race may have started, the room may be full, or the host needs to turn on Open Host.");
            } else if (joinFrames % 60 == 0) {
                // Like the friend roster page: a just-added friend never shows as hosting until its data is fetched.
                if (!friendList->IsUpdated())
                    friendList->StartReceiver();
                friendList->UpdateStatuses();
            }
            break;
        }
        default:
            break;
    }
}

static bool AcceptJoin(const char *secret) {
    if (strncmp(secret, "rr1:", 4) != 0)
        return false;
    u64 friendCode = 0;
    for (const char *c = secret + 4; *c != ':'; ++c) {
        if (*c < '0' || *c > '9')
            return false;
        friendCode = friendCode * 10 + (*c - '0');
    }
    if (friendCode == 0)
        return false;
    joinFriendCode = friendCode;
    joinState = JOIN_PENDING;
    joinFrames = 0;
    wentOnline = false;
    return true;
}

void Update(SectionId sectionId) {
    if (!Dolphin::IsWiiCompiled())
        return;
    ++frameCount;
    if (frameCount % 30 == 0)
        UpdateHost(sectionId);

    if (joinState == JOIN_NONE) {
        // Only followed from the menus, or the boot screens before them. Someone racing or in a room keeps playing.
        const bool canFollow = sectionId < SECTION_GP_INTRO || IsMainMenuSection(sectionId) || (IsWFCMenuSection(sectionId) && !IsInAnyRoom());
        char secret[64];
        if (frameCount % 30 == 0 && Dolphin::TakeDiscordJoin(secret, sizeof(secret), 0) && canFollow)
            AcceptJoin(secret);
        return;
    }

    // Give up after 2 minutes, or once registering started and the player left the WFC menu or entered a room.
    if (++joinFrames > 60 * 120 || (joinState != JOIN_PENDING && (!IsWFCMenuSection(sectionId) || IsInAnyRoom()))) {
        joinState = JOIN_NONE;
        return;
    }

    // Not while the page is already leaving, e.g. for a button pressed this frame.
    Page *top = SectionMgr::sInstance->curSection->GetTopLayerPage();
    if (top == nullptr || top->currentState != STATE_ACTIVE || top->updateState)
        return;
    if (IsWFCMenuSection(sectionId)) {
        UpdateJoin(*top);
    } else if (joinState == JOIN_PENDING && top->pageId == PAGE_MAIN_MENU && GetCurLicenseIdx() >= 0) {
        // Back on the main menu after going online means connecting failed or was declined: drop the invite.
        if (wentOnline) {
            joinState = JOIN_NONE;
            return;
        }
        // Only once a license was picked: go online the same way the "boot into online" setting does.
        wentOnline = true;
        top->ChangeSectionBySceneChange(SECTION_P1_WIFI, 0, 0.0f);
    }
}

bool TakeBootJoin() {
    if (!Dolphin::IsWiiCompiled())
        return false;
    // Discord only hands an accepted invite to the game's own application, so connect as it right away.
    Dolphin::SetDiscordClient(clientId);
    // WiiCompiled only waits when Wheel Wizard launched the game to accept an invite.
    char secret[64];
    // The game then boots straight online, so a failed connect must not send it there again.
    wentOnline = Dolphin::TakeDiscordJoin(secret, sizeof(secret), 8000) && AcceptJoin(secret);
    return wentOnline;
}

}  // namespace Invite
}  // namespace Discord
