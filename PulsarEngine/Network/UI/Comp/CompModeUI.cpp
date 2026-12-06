#include <Network/UI/Comp/CompModeUI.hpp>
#include <Network/Comp/CompMode.hpp>
#include <MarioKartWii/UI/Page/Other/SELECTStageMgr.hpp>
#include <MarioKartWii/RKNet/SELECT.hpp>
#include <MarioKartWii/UI/Page/Other/ActionLess.hpp>

namespace Pulsar {
namespace UI {

CompFormatVote::CompFormatVote() : previousCountdown(nullptr), isWaiting(false), isClosing(false) {
    this->titleBmg = BMG_COMP_FORMAT_TITLE;
    this->onButtonClickHandler.ptmf = &CompFormatVote::OnFormatClick;
    this->onButtonSelectHandler.ptmf = &CompFormatVote::OnFormatSelect;
    this->onBackPressHandler.ptmf = &CompFormatVote::OnFormatBackPress;
}

// The vote runs its own countdown and only borrows the SELECT timer display, so the voting flow's own countdown is left alone
void CompFormatVote::OnActivate() {
    this->isWaiting = false;
    this->isClosing = false;
    this->prevPageId = PAGE_NONE;
    this->backButton.isHidden = true;
    this->backButton.manipulator.inaccessible = true;
    for (u32 i = 0; i < settingsButtonCount; ++i) {
        const bool hidden = i >= Comp::FORMAT_COUNT;
        this->pageButtons[i].isHidden = hidden;
        this->pageButtons[i].manipulator.inaccessible = hidden;
        if (!hidden)
            this->pageButtons[i].SetMessage(BMG_COMP_FORMAT_FFA + i);
    }
    this->pageButtons[0].Select(0);
    this->bottomText->SetMessage(BMG_COMP_FORMAT_BOTTOM);
    this->SetPreparingRaceVisible(false);

    Pages::SELECTStageMgr *select = SectionMgr::sInstance->curSection->Get<Pages::SELECTStageMgr>();
    this->countdown.SetInitial(Comp::FORMAT_VOTE_SECONDS);
    this->countdown.isActive = true;
    this->previousCountdown = select->timerControl.countdown;
    select->timerControl.countdown = &this->countdown;
    select->timerControl.isHidden = false;
    MenuInteractable::OnActivate();
}

// The waiting page under the vote shows its message after 10 seconds
void CompFormatVote::SetPreparingRaceVisible(bool visible) {
    Pages::AutoEnding *preparingRace = SectionMgr::sInstance->curSection->Get<Pages::AutoEnding>(PAGE_AUTO_ENDING2);
    if (preparingRace == nullptr)
        return;
    preparingRace->titleText.isHidden = !visible;
    preparingRace->busySymbol.isHidden = !visible;
    if (preparingRace->messageWindow != nullptr)
        preparingRace->messageWindow->isHidden = !visible;
}

void CompFormatVote::ShowWaiting() {
    this->isWaiting = true;
    for (u32 i = 0; i < Comp::FORMAT_COUNT; ++i) {
        this->pageButtons[i].isHidden = true;
        this->pageButtons[i].manipulator.inaccessible = true;
    }
    SectionMgr::sInstance->curSection->Get<Pages::SELECTStageMgr>()->timerControl.isHidden = true;
    this->SetPreparingRaceVisible(true);
}

void CompFormatVote::OnFormatClick(PushButton &button, u32 hudSlotId) {
    if (this->isWaiting)
        return;
    Comp::CastFormatVote(button.buttonId);
    this->ShowWaiting();
}

void CompFormatVote::OnFormatSelect(PushButton &button, u32 hudSlotId) {
    this->bottomText->SetMessage(BMG_COMP_FORMAT_BOTTOM);
}

// Not voting in time means the vote does not count; the page closes once the host synced the format
void CompFormatVote::BeforeControlUpdate() {
    Pages::SELECTStageMgr *select = SectionMgr::sInstance->curSection->Get<Pages::SELECTStageMgr>();
    // The countdown keeps running after voting since the host only decides without everyone's vote once it ran out
    if (!this->isClosing && this->countdown.countdown > 0.0f) {
        this->countdown.Update();
        select->timerControl.AnimateCurrentCountDown();
        if (this->countdown.countdown <= 0.0f) {
            Comp::OnFormatVoteTimeout();
            if (!this->isWaiting)
                this->ShowWaiting();
        }
    }
    if (!this->isClosing && !Comp::IsFormatVoteActive()) {
        this->isClosing = true;
        select->timerControl.countdown = this->previousCountdown;
        select->timerControl.isHidden = false;
        select->timerControl.AnimateCurrentCountDown();
        this->SetPreparingRaceVisible(true);
        // Clicking a format leaves the menu waiting on that button, so the menu transitions would never run
        this->nextPageId = PAGE_NONE;
        this->EndStateAnimated(1, 0.0f);
    }
}

static void OpenCompFormatVote() {
    ExpSection *section = ExpSection::GetSection();
    if (Comp::IsFormatVoteActive() && section->GetPulPage<CompFormatVote>() != nullptr)
        ExpSection::AddPageLayer(*section, CompFormatVote::id);
}

// End of VotingBackPage::OnActivate
asmFunc OpenCompFormatVoteHook() {
    ASM(
        nofralloc;
        stwu r1, -0x10(r1);
        mflr r0;
        stw r0, 0x14(r1);
        bl OpenCompFormatVote;
        lwz r0, 0x14(r1);
        mtlr r0;
        addi r1, r1, 0x10;
        lwz r0, 0x24(r1);
        blr;
    )
}
kmCall(0x806501f8, OpenCompFormatVoteHook);

// The course vote waits for the format vote
static bool IsCompSelectPrepared(const RKNet::SELECTHandler *handler) {
    return !Comp::IsFormatVoteActive() && handler->IsPrepared();
}
kmCall(0x80650484, IsCompSelectPrepared);

}  // namespace UI
}  // namespace Pulsar
