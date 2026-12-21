#include <MarioKartWii/UI/Page/Menu/CupSelect.hpp>
#include <MarioKartWii/UI/Page/Menu/CourseSelect.hpp>
#include <MarioKartWii/UI/Page/Other/YesNo.hpp>
#include <MarioKartWii/UI/Page/Other/SELECTStageMgr.hpp>
#include <MarioKartWii/UI/Page/Other/Votes.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <MarioKartWii/GlobalFunctions.hpp>
#include <MarioKartWii/Archive/ArchiveFile.hpp>
#include <PulsarSystem.hpp>
#include <SlotExpansion/CupsConfig.hpp>
#include <core/egg/Archive.hpp>

namespace Pulsar {

// TrackSlot
// Patches course buttons IDs so that it goes vertical than horizontal rather than the opposite
kmWrite32(0x807e525c, 0x937403CC);  // Course buttons ids

// CourseId of 1st button is 4*CupID due to reordering
kmWrite32(0x8084182c, 0x5400103A);
kmWrite32(0x80841830, 0x60000000);

// CourseSelect::LoadNextPage patch mentioned above
int UpdateSlot(const Pages::CourseSelect *page, const CtrlMenuCourseSelectCourse *control, const PushButton *button) {
    CupsConfig *cupsConfig = CupsConfig::sInstance;
    cupsConfig->SaveSelectedCourse(*button);
    return cupsConfig->GetCorrectTrackSlot();
}

asmFunc UpdateSlotWrapper() {
    ASM(
        nofralloc;
        mflr r31;
        bl UpdateSlot;
        mtlr r31;
        mr r31, r3;
        blr;
    )
}
kmCall(0x80840858, UpdateSlotWrapper);

void SetVotedTrack(Pages::Vote *vote) {  // cast because we actually want to transmit a pulsarId
    CupsConfig *config = CupsConfig::sInstance;
    PulsarId id = config->GetSelected();
    vote->SetVotedCourseId(static_cast<CourseId>(id));
}
kmCall(0x8084099c, SetVotedTrack);

static bool ShouldForceHAWRandomVote() {
    const System *system = System::sInstance;
    if (system == nullptr || !system->IsContext(PULSAR_HAW))
        return false;

    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    if (controller == nullptr)
        return false;

    const RKNet::ControllerSub &sub = controller->subs[controller->currentSub];
    return sub.localAid != sub.hostAid;
}

static void HandleCourseSelectTimeout(Pages::YesNo *page) {
    if (page->currentState != STATE_ACTIVE)
        return;

    const SectionMgr *sectionMgr = SectionMgr::sInstance;
    if (sectionMgr == nullptr || sectionMgr->curSection == nullptr || !IsOnlineSection(sectionMgr->curSection->sectionId))
        return;

    Pages::SELECTStageMgr *selectStageMgr = sectionMgr->curSection->Get<Pages::SELECTStageMgr>();
    if (selectStageMgr == nullptr)
        return;

    if (ShouldForceHAWRandomVote() || selectStageMgr->countdown.countdown <= 0.0f) {
        selectStageMgr->countdown.countdown = 0.0f;
    }
}
kmBranch(0x80652564, HandleCourseSelectTimeout);

// CtrlMenuCupSelectCup::OnCupButtonClick patch that updates lastSelectCup so that the game remembers it in btw races
void UpdateLastSelCup(Pages::CupSelect *page, CtrlMenuCupSelectCup &cups, PushButton &button, u32 hudSlotId) {
    CupsConfig *cupsConfig = CupsConfig::sInstance;
    if (button.buttonId != cupsConfig->lastSelectedCup) {
        cupsConfig->lastSelectedCup = static_cast<PulsarCupId>(button.buttonId);
        cupsConfig->SetSelected(cupsConfig->ConvertTrack_PulsarCupToTrack(cupsConfig->lastSelectedCup, 0));
    }
    PushButton **buttons = reinterpret_cast<PushButton **>(cups.childrenGroup.controlArray);
    for (int i = 0; i < 8; ++i)
        if (buttons[i] == &button)
            cupsConfig->lastSelectedCupButtonIdx = i;
    page->LoadNextPage(cups, button, hudSlotId);
    const PulsarCupId cupId = cupsConfig->lastSelectedCup;
    Racedata::sInstance->menusScenario.settings.cupId = CupsConfig::IsRegCup(cupId) ? CupsConfig::ConvertCup_PulsarIdToRealId(cupId) : cupId % 8;
}
kmCall(0x807e5da8, UpdateLastSelCup);

// Loads correct file
static void FormatTrackPath(char *path, u32 length, const char *format, const char *fileName) {
    const CupsConfig *cupsConfig = CupsConfig::sInstance;
    PulsarId pulsarId = cupsConfig->GetWinning();  // fileName already set through racedata's courseId, which has been set to slot before
    if (Racedata::sInstance->racesScenario.settings.gamemode == MODE_AWARD || IsBattle() || CupsConfig::IsReg(pulsarId)) {
        snprintf(path, length, format, fileName);
        return;
    }

    const u8 variantIdx = cupsConfig->GetCurVariantIdx();
    const char *creatorFile = cupsConfig->GetFileName(pulsarId, variantIdx);
    const CourseId realId = CupsConfig::ConvertTrack_PulsarIdToRealId(pulsarId);
    if (creatorFile != nullptr && (realId > 119 || variantIdx > 0)) {
        snprintf(path, length, "Race/Course/%s", creatorFile);
        return;
    }

    const char *slotFormat = (variantIdx == 0) ? "Race/Course/%d" : "Race/Course/%d_%d";
    if (variantIdx == 0)
        snprintf(path, length, slotFormat, realId);
    else
        snprintf(path, length, slotFormat, realId, variantIdx);
}
kmCall(0x80540820, FormatTrackPath);
kmCall(0x80540870, FormatTrackPath);
kmCall(0x80541bc4, FormatTrackPath);
kmWrite32(0x80531fbc, 0x38800000);  // fix incorrect courseId array read
kmWrite32(0x805407d4, 0x48000020);  // prevent reuse of szs if same courseId

// Fixes GP since it usually uses racedata's courseId which only holds the slot
RacedataScenario *UseCorrectCourse(RacedataScenario *scenario) {
    CupsConfig *cupsConfig = CupsConfig::sInstance;

    cupsConfig->SetWinning(cupsConfig->ConvertTrack_PulsarCupToTrack(cupsConfig->lastSelectedCup, scenario->settings.raceNumber));
    scenario->settings.courseId = cupsConfig->GetCorrectTrackSlot();
    return scenario;
};
kmWrite32(0x8052f220, 0x60000000);

// Wrapper around function above
asmFunc UseCorrectCourseWrapper() {
    ASM(
        nofralloc;
        mflr r0;
        stw r0, 0x8(sp);
        bl UseCorrectCourse;
        lwz r0, 0x8(sp);
        mtlr r0;
        blr;
    )
}
kmBranch(0x8052f224, UseCorrectCourseWrapper);
kmPatchExitPoint(UseCorrectCourseWrapper, 0x8052f228);

static void FillRandomVSTracks(SectionParams *params, CupsConfig &cupsConfig, int startIdx) {
    PulsarId id;
    bool isRepeat;
    for (int i = startIdx; i < 32; ++i) {
        do {
            id = cupsConfig.RandomizeTrack();
            isRepeat = false;
            for (int j = 0; j < i; ++j) {
                if (params->vsTracks[j] == id) {
                    isRepeat = true;
                    break;
                }
            }
        } while (isRepeat);
        params->vsTracks[i] = static_cast<CourseId>(id);
        cupsConfig.vsTrackVariantIdx[i] = static_cast<u8>(cupsConfig.RandomizeVariant(id));
    }
}

static void VSRaceRandomFix(SectionParams *params) {
    params->vsRaceLimit = 32;
    CupsConfig *cupsConfig = CupsConfig::sInstance;
    FillRandomVSTracks(params, *cupsConfig, 0);

    cupsConfig->SetWinning(static_cast<PulsarId>(params->vsTracks[0]), cupsConfig->vsTrackVariantIdx[0]);
    Racedata::sInstance->menusScenario.settings.courseId = cupsConfig->GetCorrectTrackSlot();
};
kmBranch(0x805e32ec, VSRaceRandomFix);
kmWrite32(0x8084e5e4, 0x60000000);  // nop racedata courseId store since it's done in the function
kmWrite32(0x8084b794, 0x60000000);  // same store in multiplayer drift selection
kmBranch(0x805e3858, VSRaceRandomFix);
kmWrite32(0x8084e5ac, 0x60000000);
kmWrite32(0x8084b75c, 0x60000000);

static void AdvanceOrderedVSTrack(const CupsConfig &cupsConfig, PulsarCupId &cupId, u32 &rowIdx) {
    ++rowIdx;
    if (rowIdx == 4) {
        cupId = cupsConfig.GetNextCupId(cupId, 1);
        rowIdx = 0;
    }
}

static u8 GetOrderedVSVariantCount(const CupsConfig &cupsConfig, PulsarId trackId) {
    if (CupsConfig::IsReg(trackId))
        return 1;
    return static_cast<u8>(cupsConfig.GetTrack(trackId).variantCount + 1);
}

static u8 ClampOrderedVSVariantIdx(const CupsConfig &cupsConfig, PulsarId trackId, u8 variantIdx) {
    const u8 variantCount = GetOrderedVSVariantCount(cupsConfig, trackId);
    if (variantCount == 0 || variantIdx >= variantCount)
        return 0;
    return variantIdx;
}

static void AppendOrderedVSTrackVariants(SectionParams *params, CupsConfig &cupsConfig, PulsarCupId &cupId, u32 &rowIdx, u32 &scheduleIdx, u8 startVariantIdx, bool wrapVariants) {
    const PulsarId trackId = cupsConfig.ConvertTrack_PulsarCupToTrack(cupId, rowIdx);
    const u8 variantCount = GetOrderedVSVariantCount(cupsConfig, trackId);
    const u8 firstVariantIdx = ClampOrderedVSVariantIdx(cupsConfig, trackId, startVariantIdx);

    const u32 variantsToSchedule = wrapVariants ? variantCount : static_cast<u32>(variantCount - firstVariantIdx);
    for (u32 variantOffset = 0; variantOffset < variantsToSchedule && scheduleIdx < 32; ++variantOffset) {
        const u8 variantIdx = wrapVariants ? static_cast<u8>((firstVariantIdx + variantOffset) % variantCount) : static_cast<u8>(firstVariantIdx + variantOffset);
        params->vsTracks[scheduleIdx] = static_cast<CourseId>(trackId);
        cupsConfig.vsTrackVariantIdx[scheduleIdx] = variantIdx;
        ++scheduleIdx;
    }

    AdvanceOrderedVSTrack(cupsConfig, cupId, rowIdx);
}

static void ResolveOrderedVSStart(const CupsConfig &cupsConfig, PulsarId selectedTrack, PulsarCupId &cupId, u32 &rowIdx) {
    if (cupsConfig.IsAlphabetical() && !CupsConfig::IsReg(selectedTrack)) {
        const u32 trackIdx = static_cast<u32>(selectedTrack - PULSARID_FIRSTCT);
        cupId = static_cast<PulsarCupId>(PULSARCUPID_FIRSTCT + (cupsConfig.GetInvertedArray()[trackIdx] / 4));
        rowIdx = cupsConfig.GetInvertedArray()[trackIdx] % 4;
        return;
    }

    cupId = CupsConfig::ConvertCup_PulsarTrackToCup(selectedTrack);
    rowIdx = static_cast<u32>(selectedTrack) % 4;
}

static void FillOrderedVSTracks(SectionParams *params, CupsConfig &cupsConfig, PulsarId selectedTrack, u8 selectedVariantIdx, u32 startIdx) {
    PulsarCupId cupId;
    u32 rowIdx;
    ResolveOrderedVSStart(cupsConfig, selectedTrack, cupId, rowIdx);
    u32 idx = startIdx;

    AppendOrderedVSTrackVariants(params, cupsConfig, cupId, rowIdx, idx, selectedVariantIdx, false);
    while (idx < 32) {
        AppendOrderedVSTrackVariants(params, cupsConfig, cupId, rowIdx, idx, 0, true);
    }
}

static bool IsRandomCourseChoice(const SectionParams &params) {
    const RKSYS::Mgr *rksysMgr = RKSYS::Mgr::sInstance;
    const RKSYS::LicenseMgr &license = rksysMgr->licenses[rksysMgr->curLicenseId];
    const bool isBattle = Racedata::sInstance->menusScenario.settings.gamemode == MODE_BATTLE;
    const RKSYS::RuleIdx singleRuleIdx = isBattle ? RKSYS::RULE_1P_BATTLE : RKSYS::RULE_1P_VS;
    const RKSYS::RuleIdx multiRuleIdx = isBattle ? RKSYS::RULE_MULTI_BATTLE : RKSYS::RULE_MULTI_VS;
    const RKSYS::RuleIdx ruleIdx = params.localPlayerCount == 1 ? singleRuleIdx : multiRuleIdx;
    return license.courseChoice[ruleIdx] == RKSYS::COURSECHOICE_RANDOM;
}

// Same as GP, racedata only ever has courseId
static void VSRaceSelectedFix(SectionParams *params) {
    params->vsRaceLimit = 32;
    CupsConfig *cupsConfig = CupsConfig::sInstance;
    PulsarId selectedTrack = cupsConfig->GetSelected();
    if (selectedTrack == PULSARID_NONE)
        selectedTrack = cupsConfig->GetWinning();
    const u8 selectedVariantIdx = cupsConfig->GetCurVariantIdx();
    const u32 raceIdx = params->vsRaceNumber % params->vsRaceLimit;

    if (IsRandomCourseChoice(*params)) {
        params->vsTracks[raceIdx] = static_cast<CourseId>(selectedTrack);
        cupsConfig->vsTrackVariantIdx[raceIdx] = ClampOrderedVSVariantIdx(*cupsConfig, selectedTrack, selectedVariantIdx);
        FillRandomVSTracks(params, *cupsConfig, raceIdx + 1);
    } else {
        FillOrderedVSTracks(params, *cupsConfig, selectedTrack, selectedVariantIdx, raceIdx);
    }

    cupsConfig->SetWinning(static_cast<PulsarId>(params->vsTracks[raceIdx]), cupsConfig->vsTrackVariantIdx[raceIdx]);
    Racedata::sInstance->menusScenario.settings.courseId = cupsConfig->GetCorrectTrackSlot();
};
kmCall(0x80840a24, VSRaceSelectedFix);

CourseId VSNextTrackFix(PulsarId pulsarId) {  // properly sets the next track
    CupsConfig *cupsConfig = CupsConfig::sInstance;
    u8 variantIdx = 0;
    const SectionMgr *sectionMgr = SectionMgr::sInstance;
    if (sectionMgr != nullptr && sectionMgr->sectionParams != nullptr) {
        const SectionParams *params = sectionMgr->sectionParams;
        if (params->vsRaceLimit != 0) {
            const u32 raceIdx = params->vsRaceNumber % params->vsRaceLimit;
            if (params->vsTracks[raceIdx] == static_cast<CourseId>(pulsarId)) {
                variantIdx = cupsConfig->vsTrackVariantIdx[raceIdx];
            } else {
                for (u32 i = 0; i < 32; ++i) {
                    if (params->vsTracks[i] == static_cast<CourseId>(pulsarId)) {
                        variantIdx = cupsConfig->vsTrackVariantIdx[i];
                        break;
                    }
                }
            }
        }
    }
    cupsConfig->SetWinning(pulsarId, variantIdx);
    return cupsConfig->GetCorrectTrackSlot();
}
kmBranch(0x808606cc, VSNextTrackFix);
kmWrite32(0x808606d0, 0x4bffffd4);

kmWrite32(0x8085a944, 0x48000018);
static void DemoFix(register Racedata *raceData) {
    register CourseId id;
    asm(mr id, r0;);
    asm(stw r0, 0x1758(raceData););
    CupsConfig::sInstance->SetWinning(static_cast<PulsarId>(id));
}
kmCall(0x8085a95c, DemoFix);

static EGG::Archive *SafeMount(void *archive, EGG::Heap *heap, int align) {
    register ArchiveFile *file;
    asm(mr file, r30;);
    EGG::Archive *mounted = nullptr;
    if (archive != nullptr) {
        mounted = EGG::Archive::Mount(archive, heap, align);
    }
    file->archive = mounted;
    file->status = mounted ? ARCHIVE_STATUS_MOUNTED : ARCHIVE_STATUS_NONE;
    return mounted;
}
kmCall(0x80518f80, SafeMount);
kmWrite32(0x80518f84, 0x60000000);  // li r0, 4
kmWrite32(0x80518f88, 0x60000000);  // stw r3, 4(r30)
kmWrite32(0x80518f8c, 0x60000000);  // stw r0, 0x20(r30)

}  // namespace Pulsar
