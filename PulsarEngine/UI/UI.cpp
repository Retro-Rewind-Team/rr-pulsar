#include <MarioKartWii/UI/Page/RaceHUD/RaceHUD.hpp>
#include <MarioKartWii/UI/Layout/Layout.hpp>
#include <MarioKartWii/Archive/ArchiveMgr.hpp>
#include <UI/UI.hpp>
#include <PulsarSystem.hpp>

// Expanded Pages:
#include <Ghost/UI/ExpGhostSelect.hpp>
#include <SlotExpansion/UI/ExpCupSelect.hpp>
#include <UI/Leaderboard/ExpGPVSLeaderboardUpdate.hpp>
#include <UI/Leaderboard/ExpGPVSLeaderboardTotal.hpp>
#include <UI/Leaderboard/ExpWWLeaderboardUpdate.hpp>
#include <UI/SelectStage/ExpVotePage.hpp>
#include <AutoTrackSelect/ExpFroomMessages.hpp>
#include <Settings/UI/ExpFroomPage.hpp>
#include <Settings/UI/ExpMultiPlayer.hpp>
#include <Settings/UI/ExpOptionsPage.hpp>
#include <Settings/UI/ExpWFCMainPage.hpp>
#include <UI/ChangeCombo/ChangeCombo.hpp>

// Pulsar Custom Pages:
#include <UI/CustomItems/CustomItemPage.hpp>
#include <UI/RoomKick/RoomKickPage.hpp>
#include <UI/ExtendedTeamSelect/ExtendedTeamSelect.hpp>
#include <UI/ExtendedTeamSelect/Result/ExtendedTeamResultTotal.hpp>
#include <UI/ExtendedTeamSelect/Result/ExtendedTeamResultIrregularTotal.hpp>
#include <AutoTrackSelect/AutoVote.hpp>
#include <AutoTrackSelect/ChooseNextTrack.hpp>
#include <Gamemodes/KO/KORaceEndPage.hpp>
#include <Gamemodes/KO/KOMgr.hpp>
#include <Gamemodes/KO/KOWinnerPage.hpp>
#include <Settings/UI/SettingsPanel.hpp>
#include <Settings/UI/SettingsPageSelect.hpp>
#include <Settings/UI/CustomEngineClassPage.hpp>
#include <Network/UI/TagUI.hpp>
#include <Network/UI/TagUnlock.hpp>
#include <Settings/UI/RestrictionPages.hpp>
#include <UI/SelectStage/VariantSelect.hpp>
#include <UI/TransmissionSelect/TransmissionSelect.hpp>
#include <UI/PracticeMode/TTPractice.hpp>
#include <UI/VRLeaderboard/VRLeaderboard.hpp>
#include <Network/UI/OnlineModeSelect.hpp>
#include <Network/UI/Comp/CompFormatVote.hpp>
#include <Network/Comp/CompTeams.hpp>

namespace Pulsar {
namespace UI {

const char controlFolder[] = "control";
const char buttonFolder[] = "button";
const char raceFolder[] = "game_image";
const char bgFolder[] = "bg";

// ExpSection
static ExpSection *CreateSection() {
    ExpSection *section = new ExpSection;
    // The native Section constructor only clears its own page table.
    // Unused custom pages must also be null when a minimal section is disposed.
    memset(section->pulPages, 0, sizeof(section->pulPages));
    section->hasAutoVote = false;
    return section;
}
kmCall(0x8063504c, CreateSection);
kmWrite32(0x80635058, 0x60000000);

void ExpSection::CreatePages(ExpSection &self, SectionId id) {
    const System *system = System::sInstance;
    if (!self.hasAutoVote)
        self.CreateSectionPages(id);
    self.CreatePulPages();
}
kmCall(0x80622088, ExpSection::CreatePages);

typedef void *(*ArrayDestructor)(void *, int);
extern "C" void __destroy_new_array(void *array, ArrayDestructor destructor);
extern "C" void *__dt__16MoviePaneHandlerFv(void *handler, int shouldDelete);
static void DestroyMainLayout(nw4r::lyt::Layout *layout, s32) {
    MainLayout *mainLayout = reinterpret_cast<MainLayout *>(reinterpret_cast<u8 *>(layout) - 4);
    __destroy_new_array(mainLayout->moviePaneHandlerArray, __dt__16MoviePaneHandlerFv);
    mainLayout->moviePaneHandlerArray = nullptr;
    layout->~Layout();
}
kmCall(0x805e86c4, DestroyMainLayout);

void ExpSection::CreatePulPages() {
    const System *system = System::sInstance;
    switch (this->sectionId) {
        case SECTION_GP:  // 0x1e
        case SECTION_TT:  // 0x1f
        case SECTION_P1VS:  // 0x20
        case SECTION_P2VS:  // 0x21
        case SECTION_P3VS:  // 0x22
        case SECTION_P4VS:  // 0x23
        case SECTION_P1TEAM_VS:  // 0x24
        case SECTION_P2TEAM_VS:  // 0x25
        case SECTION_P3TEAM_VS:  // 0x26
        case SECTION_P4TEAM_VS:  // 0x27
            if (system->IsContext(PULSAR_MODE_OTT)) {
                this->CreateAndInitPage(*this, PAGE_TT_SPLITS);
                Pages::RaceHUD::sInstance->nextPageId = PAGE_TT_SPLITS;
            }
            if (system->IsContext(PULSAR_EXTENDEDTEAMS)) {
                this->CreateAndInitPage(*this, PULPAGE_EXTENDEDTEAMS_RESULT_TOTAL);
                this->CreateAndInitPage(*this, PULPAGE_EXTENDEDTEAMS_RESULT_TOTAL_IRREGULAR);
            }
            break;
        case SECTION_P2_WIFI_VS_VOTING:
        case SECTION_P2_WIFI_BATTLE_VOTING:
        case SECTION_P1_WIFI_FROOM_VS_VOTING:  // 0x60
        case SECTION_P1_WIFI_FROOM_TEAMVS_VOTING:  // 0x61
        case SECTION_P1_WIFI_FROOM_BALLOON_VOTING:  // 0x62
        case SECTION_P1_WIFI_FROOM_COIN_VOTING:  // 0x63
        case SECTION_P2_WIFI_FROOM_VS_VOTING:  // 0x64
        case SECTION_P2_WIFI_FROOM_TEAMVS_VOTING:  // 0x65
        case SECTION_P2_WIFI_FROOM_BALLOON_VOTING:  // 0x66
        case SECTION_P2_WIFI_FROOM_COIN_VOTING:  // 0x67
            if (this->GetPulPage<SettingsPanel>() == nullptr)
                this->CreateAndInitPage(*this, SettingsPanel::id);
            this->CreateAndInitPage(*this, SettingsPageSelect::id);
            this->CreateAndInitPage(*this, PULPAGE_BADGESELECT);
            if (Comp::IsFormatVoteActive())
                this->CreateAndInitPage(*this, CompFormatVote::id);
            break;

        case SECTION_P1_WIFI_VS:  // 0x68
        case SECTION_P2_WIFI_VS:  // 0x69
        case SECTION_P1_WIFI_FRIEND_VS:  // 0x70
        case SECTION_P1_WIFI_FRIEND_TEAMVS:  // 0x71
        case SECTION_P2_WIFI_FRIEND_VS:  // 0x74
        case SECTION_P2_WIFI_FRIEND_TEAMVS:  // 0x75
        case SECTION_P1_WIFI_FRIEND_BALLOON:
        case SECTION_P1_WIFI_FRIEND_COIN:
        case SECTION_P2_WIFI_FRIEND_BALLOON:
        case SECTION_P2_WIFI_FRIEND_COIN:
            if (system->IsContext(PULSAR_MODE_OTT)) {
                this->CreateAndInitPage(*this, PAGE_TT_SPLITS);
                Pages::RaceHUD::sInstance->nextPageId = PAGE_TT_SPLITS;
            }
            if (system->IsContext(PULSAR_MODE_KO)) {
                this->CreateAndInitPage(*this, KO::RaceEndPage::id);
                this->CreateAndInitPage(*this, KO::WinnerPage::id);
            }
            if (system->IsContext(PULSAR_EXTENDEDTEAMS)) {
                this->CreateAndInitPage(*this, PULPAGE_EXTENDEDTEAMS_RESULT_TOTAL);
                this->CreateAndInitPage(*this, PULPAGE_EXTENDEDTEAMS_RESULT_TOTAL_IRREGULAR);
            }
            break;
        case SECTION_P1_WIFI:  // 0x55
        case SECTION_P1_WIFI_FROM_FROOM_RACE:  // 0x56
        case SECTION_P1_WIFI_FROM_FIND_FRIEND:  // 0x57
        case SECTION_P2_WIFI:  // 0x5b
        case SECTION_P2_WIFI_FROM_FROOM_RACE:  // 0x5c
        case SECTION_P2_WIFI_FROM_FIND_FRIEND:
            CreateAndInitPage(*this, RegionPage::id);
            if (Tag::count)
                CreateAndInitPage(*this, TagUI::id);
            CreateAndInitPage(*this, TagUnlock::id);
        case SECTION_SINGLE_P_FROM_MENU:  // 0x48
        case SECTION_SINGLE_P_TT_CHANGE_CHARA:  // 0x49
        case SECTION_SINGLE_P_TT_CHANGE_COURSE:  // 0x4a
        case SECTION_SINGLE_P_VS_NEXT_RACE:  // 0x4b
        case SECTION_SINGLE_P_BT_NEXT_BATTLE:  // 0x4c
        case SECTION_SINGLE_P_MR_CHOOSE_MISSION:  // 0x4d
        case SECTION_SINGLE_P_CHAN_RACE_GHOST:  // 0x4e
        case SECTION_SINGLE_P_LIST_RACE_GHOST:  // 0x50
        case SECTION_OPTIONS:  // 0x8c
            this->CreateAndInitPage(*this, CustomItemPage::id);
        case SECTION_P1_WIFI_VS_VOTING:  // 0x60
        case SECTION_P1_WIFI_BATTLE_VOTING:
            if (this->GetPulPage<SettingsPanel>() == nullptr)
                this->CreateAndInitPage(*this, SettingsPanel::id);
            this->CreateAndInitPage(*this, SettingsPageSelect::id);
            this->CreateAndInitPage(*this, PULPAGE_BADGESELECT);
            this->CreateAndInitPage(*this, VRLeaderboardPage::id);
            if (this->sectionId >= SECTION_SINGLE_P_FROM_MENU && this->sectionId <= SECTION_SINGLE_P_LIST_RACE_GHOST) {
                this->CreateAndInitPage(*this, TTPractice::SelectPage::id);
                this->CreateAndInitPage(*this, TTPractice::ConfirmPage::id);
            }
            if (this->sectionId >= SECTION_P1_WIFI && this->sectionId <= SECTION_P1_WIFI_FROM_FIND_FRIEND) {
                this->CreateAndInitPage(*this, OnlineModeSelect::id);
            }
            break;
        case SECTION_LOCAL_MULTIPLAYER:  // 0x54
            this->CreateAndInitPage(*this, SettingsPanel::id);
            this->CreateAndInitPage(*this, SettingsPageSelect::id);
            this->CreateAndInitPage(*this, CustomItemPage::id);
            break;
    }
    Pages::CourseSelect *coursePage = SectionMgr::sInstance->curSection->Get<Pages::CourseSelect>();
    if (coursePage != nullptr) {
        this->CreateAndInitPage(*this, PULPAGE_VARIANTSELECT);
    }
    if (this->hasAutoVote) {
        this->CreateAndInitPage(*this, PAGE_AUTO_ENDING2);
        this->CreateAndInitPage(*this, PAGE_MESSAGEBOX);
        this->CreateAndInitPage(*this, PAGE_SELECT_STAGE_MGR);
    }
    if (this->Get<ExpFroom>() != nullptr) {
        this->CreateAndInitPage(*this, RoomKickPage::id);
        this->CreateAndInitPage(*this, PULPAGE_EXTENDEDTEAMSELECT);
        this->CreateAndInitPage(*this, CustomEngineClassPage::id);
    }
    // The section is created before the offline VS gamemode is necessarily written to
    // menusScenario. Create the keyboard whenever this section owns VSSettings, then
    // let the VSSettings hooks decide at runtime whether the Custom option is active.
    if (this->Get<Pages::VSSettings>() != nullptr && this->GetPulPage<CustomEngineClassPage>() == nullptr) {
        this->CreateAndInitPage(*this, CustomEngineClassPage::id);
    }
    if (this->Get<Pages::DriftSelect>() != nullptr) {
        this->CreateAndInitPage(*this, TransmissionSelect::id);
    }
    if (this->Get<Pages::MultiDriftSelect>() != nullptr) {
        this->CreateAndInitPage(*this, MultiTransmissionSelect::id);
    }

    const bool canOpenRestrictionSettings = this->Get<ExpFroom>() != nullptr || this->sectionId == SECTION_P1_WIFI || this->sectionId == SECTION_P1_WIFI_FROM_FROOM_RACE
      || this->sectionId == SECTION_P1_WIFI_FROM_FIND_FRIEND || this->sectionId == SECTION_P2_WIFI || this->sectionId == SECTION_P2_WIFI_FROM_FROOM_RACE;
    if (canOpenRestrictionSettings && this->GetPulPage<SettingsPanel>() != nullptr) {
        if (this->GetPulPage<CharacterRestrictionPage>() == nullptr)
            this->CreateAndInitPage(*this, CharacterRestrictionPage::id);
        if (this->GetPulPage<VehicleRestrictionWeightPage>() == nullptr)
            this->CreateAndInitPage(*this, VehicleRestrictionWeightPage::id);
        if (this->GetPulPage<VehicleRestrictionPage>() == nullptr)
            this->CreateAndInitPage(*this, VehicleRestrictionPage::id);
    }
}

void ExpSection::CreateAndInitPage(ExpSection &self, u32 id) {
    Page *page;
    PageId initId = static_cast<PageId>(id);  // in case a pulpage wants a specific init id
    switch (id) {
        case PAGE_CUP_SELECT:
            page = new ExpCupSelect;
            break;
        case PAGE_GHOST_SELECT:
            page = new ExpGhostSelect;
            break;
        case PAGE_FRIEND_ROOM:
            page = new ExpFroom;
            break;
        case PAGE_OPTIONS:
            page = new ExpOptions;
            break;
        case PAGE_WFC_MAIN:
            page = new ExpWFCMain;
            break;
        case PAGE_WFC_MODE_SELECT:
            page = new ExpWFCModeSel;
            break;
        case PAGE_MULTIPLAYER_MENU:
            page = new ExpMultiPlayer;
            break;
        case PAGE_VR:
            page = new ExpVR;
            break;
        case PAGE_CHARACTER_SELECT:
            page = new ExpCharacterSelect;
            break;
        case PAGE_KART_SELECT:
            page = new ExpKartSelect;
            break;
        case PAGE_BATTLE_KART_SELECT:
            page = new ExpBattleKartSelect;
            break;
        case PAGE_MULTIPLAYER_KART_SELECT:
            page = new ExpMultiKartSelect;
            break;
        case PAGE_SELECT_STAGE_MGR:
            if (self.hasAutoVote)
                page = new AutoVote;
            else
                page = new Pages::SELECTStageMgr;
            break;
        case PAGE_GPVS_LEADERBOARD_UPDATE:
            page = new ExpGPVSLeaderboardUpdate;
            break;
        case PAGE_GPVS_TOTAL_LEADERBOARDS:
            page = new ExpGPVSLeaderboardTotal;
            break;
        case PAGE_WW_LEADERBOARDS_UPDATE:
            page = new ExpWWLeaderboardUpdate;
            break;
        case PAGE_VOTE:
            page = new ExpVotePage;
            break;
            // PULPAGES
        case ChooseNextTrack::id:
            initId = ChooseNextTrack::fakeId;
            page = new ChooseNextTrack;
            break;
        case RoomKickPage::id:
            page = new RoomKickPage;
            break;
        case KO::RaceEndPage::id:
            initId = KO::RaceEndPage::fakeId;
            page = new KO::RaceEndPage;
            break;
        case KO::WinnerPage::id:
            page = new KO::WinnerPage;
            break;
        case SettingsPanel::id:
            page = new SettingsPanel;
            break;
        case SettingsPageSelect::id:
            page = new SettingsPageSelect;
            break;
        case CustomEngineClassPage::id:
            page = new CustomEngineClassPage;
            break;
        case TagUnlock::id:
            page = new TagUnlock;
            break;
        case TagUI::id:
            page = new TagUI;
            break;
        case RegionPage::id:
            page = new RegionPage;
            break;
        case CharacterRestrictionPage::id:
            page = new CharacterRestrictionPage;
            break;
        case VehicleRestrictionWeightPage::id:
            page = new VehicleRestrictionWeightPage;
            break;
        case VehicleRestrictionPage::id:
            page = new VehicleRestrictionPage;
            break;
        case PULPAGE_BADGESELECT:
            page = new SettingsPageSelect(true);
            break;
        case ExtendedTeamSelect::id:
            page = new ExtendedTeamSelect;
            break;
        case ExtendedTeamResultTotal::id:
            page = new ExtendedTeamResultTotal;
            break;
        case ExtendedTeamResultIrregularTotal::id:
            page = new ExtendedTeamResultIrregularTotal;
            break;
        case PULPAGE_VARIANTSELECT:
            page = new VariantSelect;
            break;
        case VRLeaderboardPage::id:
            page = new VRLeaderboardPage;
            break;
        case TransmissionSelect::id:
            page = new TransmissionSelect;
            break;
        case MultiTransmissionSelect::id:
            page = new MultiTransmissionSelect;
            break;
        case CustomItemPage::id:
            page = new CustomItemPage;
            break;
        case TTPractice::SelectPage::id:
            page = new TTPractice::SelectPage;
            break;
        case TTPractice::ConfirmPage::id:
            page = new TTPractice::ConfirmPage;
            break;
        case OnlineModeSelect::id:
            page = new OnlineModeSelect;
            break;
        case CompFormatVote::id:
            page = new CompFormatVote;
            break;
        default:
            page = self.CreatePageById(initId);
    }
    if (id < PULPAGE_INITIAL)
        self.Set(page, initId);
    else
        self.SetPulPage(page, static_cast<PulPageId>(id));

    Page *characterSelect = nullptr;
    if (id == CharacterRestrictionPage::id) {
        characterSelect = self.pages[PAGE_CHARACTER_SELECT];
        self.pages[PAGE_CHARACTER_SELECT] = page;
    }
    page->Init(initId);
    if (id == CharacterRestrictionPage::id)
        self.pages[PAGE_CHARACTER_SELECT] = characterSelect;
}
kmBranch(0x80622d08, ExpSection::CreateAndInitPage);

void ExpSection::DisposePulPages(SectionPad &pad, bool enablePointer) {
    pad.EnablePointer(enablePointer);  // default
    register ExpSection *section;
    asm(mr section, r31;);
    for (int pulPageId = 0; pulPageId < PULPAGE_MAX; ++pulPageId) {
        Page *page = section->pulPages[pulPageId];
        if (page != nullptr) {
            page->Dispose();
            delete page;
        }
    }
}
kmCall(0x80622268, ExpSection::DisposePulPages);

void ExpSection::AddPageLayer(ExpSection &self, u32 id) {
    AddPageLayerAnimatedReturnTopLayer(self, id, 0xff);
}
kmBranch(0x80622da0, ExpSection::AddPageLayer);

Page *ExpSection::AddPageLayerAnimatedReturnTopLayer(ExpSection &self, u32 id, u32 animDirection) {
    if (animDirection == 0xff)
        animDirection = self.animDirection;
    Page *page;
    if (id < PULPAGE_INITIAL) {
        page = self.pages[id];
    } else
        page = self.pulPages[id - PULPAGE_INITIAL];

    self.activePages[++self.layerCount] = page;
    if (animDirection != 0xffffffff)
        page->animationDirection = animDirection;  // inlined Page::SetAnimDirection
    page->Activate();
    return page;
}
kmBranch(0x80622e00, ExpSection::AddPageLayerAnimatedReturnTopLayer);

kmWrite32(0x80623128, 0x48000020);  // skip the usual activate
kmWrite32(0x80623140, 0x60000000);  // nop layerCount increase, as AddPageLayer will do it for us
kmWrite32(0x80623144, 0x60000000);  // nop setanimdirection as r29 is faulty

void ExpSection::SetNextPage(u32 id, u32 animDirection) {
    register ExpSection *self;
    asm(mr self, r28;);
    AddPageLayerAnimatedReturnTopLayer(*self, id, animDirection);
}
kmCall(0x8062314c, ExpSection::SetNextPage);

// Various Util funcs
void ChangeImage(LayoutUIControl &control, const char *paneName, const char *tplName) {
    TPLPalettePtr tplRes = static_cast<TPLPalettePtr>(control.layout.resources->multiArcResourceAccessor.GetResource(lyt::res::RESOURCETYPE_TEXTURE, tplName));
    if (tplRes == nullptr) {
        Section *section = SectionMgr::sInstance->curSection;
        if (section && section->resourceAccessorList) {
            LayoutResourceAccessor *acc = *reinterpret_cast<LayoutResourceAccessor **>(section->resourceAccessorList);
            for (; acc != nullptr; acc = acc->prev) {
                tplRes = static_cast<TPLPalettePtr>(acc->multiArcResourceAccessor.GetResource(lyt::res::RESOURCETYPE_TEXTURE, tplName));
                if (tplRes)
                    break;
            }
        }
    }
    if (tplRes != nullptr) {
        lyt::Pane *pane = control.layout.GetPaneByName(paneName);
        if (pane)
            pane->GetMaterial()->GetTexMapAry()->ReplaceImage(tplRes);
    }
};

// Implements the use of Pulsar's BMGHolder when needed
enum BMGType {
    BMG_NORMAL,
    CUSTOM_BMG,
};
BMGType isCustom;

static int GetMsgIdxByBmgId(const BMGHolder &bmg, s32 bmgId) {
    if (bmg.bmgFile == nullptr || bmg.messageIds == nullptr)
        return -1;
    const BMGMessageIds &msgIds = *bmg.messageIds;
    int ret = -1;
    for (int i = 0; i < msgIds.msgCount; ++i) {
        int curBmgId = msgIds.messageIds[i];
        if (curBmgId == bmgId) {
            ret = i;
            break;
        } else if (curBmgId > bmgId)
            break;
    }
    return ret;
}

static const BMGHolder *matchedCustomBmg = nullptr;

static const BMGHolder *GetCountryBmg() {
    static BMGHolder countryBmg;
    static const void *loadedFile = nullptr;

    ArchiveMgr *archiveMgr = ArchiveMgr::sInstance;
    if (archiveMgr == nullptr)
        return nullptr;

    void *file = archiveMgr->GetFile(ARCHIVE_HOLDER_UI, "message/Country.bmg", nullptr);
    if (file == nullptr) {
        loadedFile = nullptr;
        countryBmg.bmgFile = nullptr;
        return nullptr;
    }

    if (file != loadedFile) {
        countryBmg.Init(*reinterpret_cast<const BMGHeader *>(file));
        loadedFile = file;
    }
    return &countryBmg;
}

static const BMGHolder *GetCharaNameBmg() {
    static BMGHolder charaNameBmg;
    static const void *loadedFile = nullptr;

    ArchiveMgr *archiveMgr = ArchiveMgr::sInstance;
    if (archiveMgr == nullptr)
        return nullptr;

    void *file = archiveMgr->GetFile(ARCHIVE_HOLDER_UI, "message/CharaName.bmg", nullptr);
    if (file == nullptr) {
        loadedFile = nullptr;
        charaNameBmg.bmgFile = nullptr;
        return nullptr;
    }

    if (file != loadedFile) {
        charaNameBmg.Init(*reinterpret_cast<const BMGHeader *>(file));
        loadedFile = file;
    }
    return &charaNameBmg;
}

static const BMGHolder *GetCharaRRBmg() {
    static BMGHolder charaRRBmg;
    static const void *loadedFile = nullptr;

    ArchiveMgr *archiveMgr = ArchiveMgr::sInstance;
    if (archiveMgr == nullptr)
        return nullptr;

    void *file = archiveMgr->GetFile(ARCHIVE_HOLDER_UI, "message/CharaRR.bmg", nullptr);
    if (file == nullptr) {
        loadedFile = nullptr;
        charaRRBmg.bmgFile = nullptr;
        return nullptr;
    }

    if (file != loadedFile) {
        charaRRBmg.Init(*reinterpret_cast<const BMGHeader *>(file));
        loadedFile = file;
    }
    return &charaRRBmg;
}

static const BMGHolder *GetCreditsBMG() {
    static BMGHolder creditsBmg;
    static const void *loadedFile = nullptr;

    ArchiveMgr *archiveMgr = ArchiveMgr::sInstance;
    if (archiveMgr == nullptr)
        return nullptr;

    void *file = archiveMgr->GetFile(ARCHIVE_HOLDER_UI, "message/Credits.bmg", nullptr);
    if (file == nullptr) {
        loadedFile = nullptr;
        creditsBmg.bmgFile = nullptr;
        return nullptr;
    }

    if (file != loadedFile) {
        creditsBmg.Init(*reinterpret_cast<const BMGHeader *>(file));
        loadedFile = file;
    }
    return &creditsBmg;
}

static const BMGHolder *GetCommonBmg() {
    static BMGHolder commonBmg;
    static const void *loadedFile = nullptr;
    static const void *loadedArchive = nullptr;

    ArchiveMgr *archiveMgr = ArchiveMgr::sInstance;
    if (archiveMgr == nullptr)
        return nullptr;

    ArchivesHolder *uiHolder = archiveMgr->archivesHolders[ARCHIVE_HOLDER_UI];
    if (uiHolder == nullptr)
        return nullptr;

    //  If custom assets archive is already mounted and unchanged, return cached BMGHolder
    if (uiHolder->archiveCount > 3) {
        const ArchiveFile &assetsFile = uiHolder->archives[3];
        if (assetsFile.archive != nullptr && assetsFile.archive == loadedArchive && loadedFile != nullptr) {
            return &commonBmg;
        }
    }

    const void *currentArchive = nullptr;
    void *file = nullptr;

    for (int i = static_cast<int>(uiHolder->archiveCount) - 1; i >= 0; --i) {
        file = uiHolder->archives[i].GetFile("message/Common.bmg", nullptr);
        if (file != nullptr) {
            currentArchive = uiHolder->archives[i].archive;
            break;
        }
    }
    if (file == nullptr) {
        file = archiveMgr->GetFile(ARCHIVE_HOLDER_UI, "message/Common.bmg", nullptr);
    }
    if (file == nullptr) {
        loadedFile = nullptr;
        loadedArchive = nullptr;
        commonBmg.bmgFile = nullptr;
        return nullptr;
    }

    if (file != loadedFile || currentArchive != loadedArchive) {
        commonBmg.Init(*reinterpret_cast<const BMGHeader *>(file));
        loadedFile = file;
        loadedArchive = currentArchive;
    }
    return &commonBmg;
}

static int GetMsgIdxById(const BMGHolder &normalHolder, s32 bmgId) {
    int ret;
    const BMGHolder *countryBmg = GetCountryBmg();
    if (countryBmg != nullptr) {
        ret = GetMsgIdxByBmgId(*countryBmg, bmgId);
        if (ret >= 0) {
            isCustom = CUSTOM_BMG;
            matchedCustomBmg = countryBmg;
            return ret;
        }
    }
    const BMGHolder *charaNameBmg = GetCharaNameBmg();
    if (charaNameBmg != nullptr) {
        ret = GetMsgIdxByBmgId(*charaNameBmg, bmgId);
        if (ret >= 0) {
            isCustom = CUSTOM_BMG;
            matchedCustomBmg = charaNameBmg;
            return ret;
        }
    }
    const BMGHolder *charaRRBmg = GetCharaRRBmg();
    if (charaRRBmg != nullptr) {
        ret = GetMsgIdxByBmgId(*charaRRBmg, bmgId);
        if (ret >= 0) {
            isCustom = CUSTOM_BMG;
            matchedCustomBmg = charaRRBmg;
            return ret;
        }
    }
    const BMGHolder *creditsBmg = GetCreditsBMG();
    if (creditsBmg != nullptr) {
        ret = GetMsgIdxByBmgId(*creditsBmg, bmgId);
        if (ret >= 0) {
            isCustom = CUSTOM_BMG;
            matchedCustomBmg = creditsBmg;
            return ret;
        }
    }
    const BMGHolder *commonBmg = GetCommonBmg();
    if (commonBmg != nullptr) {
        ret = GetMsgIdxByBmgId(*commonBmg, bmgId);
        if (ret >= 0) {
            isCustom = CUSTOM_BMG;
            matchedCustomBmg = commonBmg;
            return ret;
        }
    }
    isCustom = BMG_NORMAL;
    matchedCustomBmg = nullptr;
    ret = GetMsgIdxByBmgId(normalHolder, bmgId);
    if (ret >= 0)
        return ret;

    ret = GetMsgIdxByBmgId(System::sInstance->GetBMG(), bmgId);
    if (ret >= 0) {
        isCustom = CUSTOM_BMG;
        matchedCustomBmg = &System::sInstance->GetBMG();
        return ret;
    }
    ret = GetMsgIdxByBmgId(System::sInstance->GetBMGCT(), bmgId);
    if (ret >= 0) {
        isCustom = CUSTOM_BMG;
        matchedCustomBmg = &System::sInstance->GetBMGCT();
        return ret;
    }
    ret = GetMsgIdxByBmgId(System::sInstance->GetBMGBT(), bmgId);
    if (ret >= 0) {
        isCustom = CUSTOM_BMG;
        matchedCustomBmg = &System::sInstance->GetBMGBT();
        return ret;
    }
    return -1;
}
kmBranch(0x805f8c88, GetMsgIdxById);

wchar_t *GetMsgByMsgIdx(const BMGHolder &bmg, s32 msgIdx) {
    const BMGInfo &info = *bmg.info;
    if (msgIdx < 0 || msgIdx >= info.msgCount)
        return nullptr;
    const u32 offset = info.entries[msgIdx].dat1Offset & 0xFFFFFFFE;
    const BMGData &data = *bmg.data;
    return reinterpret_cast<wchar_t *>((u8 *)&data + offset);
}

wchar_t *GetMsg(const BMGHolder &normalHolder, s32 msgIdx) {
    wchar_t *ret = nullptr;
    if (isCustom == CUSTOM_BMG && matchedCustomBmg != nullptr) {
        ret = GetMsgByMsgIdx(*matchedCustomBmg, msgIdx);
    }
    if (ret == nullptr)
        ret = GetMsgByMsgIdx(normalHolder, msgIdx);
    return ret;
}
kmBranch(0x805f8cf0, GetMsg);

const u8 *GetFontIndex(const BMGHolder &bmg, s32 msgIdx) {
    const BMGInfo &info = *bmg.info;
    if (msgIdx < 0 || msgIdx >= info.msgCount)
        return nullptr;
    return &info.entries[msgIdx].font;
};

const u8 *GetFont(const BMGHolder &normalHolder, s32 msgIdx) {
    const u8 *ret = nullptr;
    if (isCustom == CUSTOM_BMG && matchedCustomBmg != nullptr) {
        ret = GetFontIndex(*matchedCustomBmg, msgIdx);
    }
    if (ret == nullptr)
        ret = GetFontIndex(normalHolder, msgIdx);
    return ret;
}
kmBranch(0x805f8d2c, GetFont);

const wchar_t *GetCustomMsg(s32 bmgId) {
    const BMGHolder &bmg = System::sInstance->GetBMG();
    int msgIdx = GetMsgIdxById(bmg, bmgId);
    if (isCustom == CUSTOM_BMG && matchedCustomBmg != nullptr) {
        return GetMsgByMsgIdx(*matchedCustomBmg, msgIdx);
    }
    return GetMsgByMsgIdx(bmg, msgIdx);
}
void ResetMatColor(lyt::Pane *pane, u32 color) {
    lyt::Material *mat = pane->material;
    ut::Color colors(color);
    mat->tevColours[0].r = colors.r;
    mat->tevColours[0].g = colors.g;
    mat->tevColours[0].b = colors.b;
    mat->tevColours[0].a = colors.a;
    mat->tevColours[1].r = 0xff;
    mat->tevColours[1].g = 0xff;
    mat->tevColours[1].b = 0xff;
    mat->tevColours[1].a = 0xff;
}
void UnbindRLMC(lyt::Material *mat) {
    for (ut::LinkList<lyt::AnimationLink, offsetof(lyt::AnimationLink, link)>::Iterator it = mat->animLinkList.GetBeginIter(); it != mat->animLinkList.GetEndIter(); ++it) {
        if (!it->disable) {
            lyt::AnimTransform *anim = it->animTrans;
            u32 idx = it->idx;
            const lyt::res::AnimationBlock *res = anim->resource;
            u32 animOffsets = ut::ConvertOffsToPtr<u32>(res, res->animOffsetToAnimOffsetsArray)[idx];
            const lyt::res::AnimationContent *animContent = ut::ConvertOffsToPtr<lyt::res::AnimationContent>(res, animOffsets);

            const u32 *animInfoOffsets = ut::ConvertOffsToPtr<u32>(animContent, sizeof(*animContent));
            for (int i = 0; i < animContent->infoCount; ++i) {
                const lyt::res::AnimationInfo *animInfo = ut::ConvertOffsToPtr<lyt::res::AnimationInfo>(animContent, animInfoOffsets[i]);
                if (animInfo->kind == lyt::res::ANIMATIONTYPE_RLMC)
                    mat->UnbindAnimation(anim);
            }
        }
        if (mat->animLinkList.GetSize() == 0)
            break;
    }
}

}  // namespace UI
}  // namespace Pulsar
