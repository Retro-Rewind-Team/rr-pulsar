#ifndef _PUL_VRLEADERBOARD_
#define _PUL_VRLEADERBOARD_

#include <kamek.hpp>
#include <MarioKartWii/UI/Page/Page.hpp>
#include <MarioKartWii/UI/Ctrl/Menu/CtrlMenuText.hpp>
#include <MarioKartWii/UI/Ctrl/UIControl.hpp>
#include <MarioKartWii/Mii/MiiGroup.hpp>
#include <core/rvl/RFL/RFLTypes.hpp>
#include <UI/UI.hpp>

namespace Pulsar {
namespace UI {

class VRLeaderboardPage : public Page {
public:
    static const PulPageId id = PULPAGE_VRLEADERBOARD;
    static const int kRowsPerPage = 10;
    static const int kPagesPerAPIFetch = 5;
    static const int kPageCount = 50;
    static const int kMaxEntries = kRowsPerPage * kPagesPerAPIFetch;
    static const u32 kWorkBufSize = 0x20000;
    static const u32 kRequestTimeoutMs = 45000;

    static void CheckPlacement();
    static void UpdatePlacement();

    VRLeaderboardPage();
    ~VRLeaderboardPage() override;

    PageId GetNextPage() const override;
    void OnInit() override;
    void OnActivate() override;
    void OnDeactivate() override;
    void BeforeEntranceAnimations() override;
    void OnUpdate() override;

private:
    enum FetchState {
        FETCH_PENDING,
        FETCH_REQUESTING,
        FETCH_RECEIVED,
        FETCH_FAILED,
        FETCH_SHOWN,
        FETCH_ERROR_SHOWN,
    };

    struct Entry {
        wchar_t name[24];
        u32 vr;
        u32 rank;
        RFL::StoreData miiData;
        u64 friendCode;
    };

    static void CopyMiiName(Entry &entry);
    static int ParseResponse(const char *json);
    static void OnLeaderboardReceived(s32 result, void *response, void *userdata);
    static void StartFetch(u32 apiPage);

    static FetchState s_fetchState;
    static Entry *s_entries;
    static int s_entryCount;
    static u32 s_apiPage;
    static u64 s_ownFriendCode;
    static u32 s_scanPid;
    static u32 FindPlacement();
    static u32 s_entrySoundCount;

    // The work buffer belongs to NHTTP until the callback runs, so a new request waits for the
    // previous one to finish. Bumping the generation makes that late callback get ignored.
    static u32 s_requestGeneration;
    static bool s_requestInFlight;
    static u64 s_requestStartTime;
    static void *s_requestWorkBuf;
    static char s_requestUrl[64];

    void OnBackPress(u32 hudSlotId);
    void OnBackButtonClick(PushButton &button, u32 hudSlotId);
    void RequestCurPage();
    void ShowMessage(const wchar_t *bottomMessage, const wchar_t *rowMessage);
    void ShowResults();

    CtrlMenuPageTitleText *titleText;
    CtrlMenuInstructionText *bottomText;
    CtrlMenuBackButton *backButton;
    LayoutUIControl *rows[kRowsPerPage];
    MiiGroup *miiGroup;

    ControlsManipulatorManager *controlsManipulatorManager;
    PtmfHolder_2A<VRLeaderboardPage, void, PushButton &, u32> onBackButtonClickHandler;
    PtmfHolder_1A<VRLeaderboardPage, void, u32> onBackPressHandler;

    PageId nextPageId;
    u8 curPage;
};

}  // namespace UI
}  // namespace Pulsar

#endif
