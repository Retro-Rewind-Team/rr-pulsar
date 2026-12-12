#include <Network/UI/Comp/CompFormatVote.hpp>
#include <Network/Comp/CompTeams.hpp>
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

// Borrow the SELECT timer display while leaving its countdown running separately.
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

void CompFormatVote::CastVote(u8 vote) {
    Comp::localVote = vote;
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
    this->CastVote(button.buttonId + 1);
}

void CompFormatVote::OnFormatSelect(PushButton &button, u32 hudSlotId) {
    this->bottomText->SetMessage(BMG_COMP_FORMAT_BOTTOM);
}

void CompFormatVote::BeforeControlUpdate() {
    if (this->isClosing)
        return;

    Pages::SELECTStageMgr *select = SectionMgr::sInstance->curSection->Get<Pages::SELECTStageMgr>();
    if (this->countdown.countdown > 0.0f) {
        this->countdown.Update();
        select->timerControl.AnimateCurrentCountDown();
        if (this->countdown.countdown <= 0.0f && !this->isWaiting)
            this->CastVote(Comp::FORMAT_COUNT + 1);
    }
    if (!Comp::IsFormatVoteActive()) {
        this->isClosing = true;
        select->timerControl.countdown = this->previousCountdown;
        select->timerControl.isHidden = false;
        select->timerControl.AnimateCurrentCountDown();
        this->SetPreparingRaceVisible(true);
        this->nextPageId = PAGE_NONE;
        this->EndStateAnimated(1, 0.0f);
    }
}

static bool CanStartVote(const RKNet::SELECTHandler *handler) {
    return !Comp::IsFormatVoteActive() && handler->IsPrepared();
}
kmCall(0x80650484, CanStartVote);

}  // namespace UI
}  // namespace Pulsar
