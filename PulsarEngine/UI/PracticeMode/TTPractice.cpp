#include <kamek.hpp>
#include <Gamemodes/PracticeMode/TTPracticeInternal.hpp>
#include <Settings/Settings.hpp>
#include <Settings/UI/SettingsPanel.hpp>
#include <UI/PracticeMode/TTPractice.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <MarioKartWii/UI/Page/RaceMenu/TTEnd.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>

namespace Pulsar {
namespace TTPractice {

static const float BUTTON_X_OFFSET = -110.0f;
static const char *const BUTTON_VARIANTS[2] = {"ButtonManual", "ButtonNormal"};

static const u32 SELECT_BUTTON_BMGS[2] = {UI::BMG_TT_NORMAL_BUTTON, UI::BMG_TT_PRACTICE_BUTTON};
static const u32 SELECT_BOTTOM_BMGS[2] = {UI::BMG_TT_NORMAL_BOTTOM, UI::BMG_TT_PRACTICE_BOTTOM};
static const u32 CONFIRM_BUTTON_BMGS[2] = {UI::BMG_TT_START_RACE_BUTTON, UI::BMG_TT_PRACTICE_SETTINGS_BUTTON};
static const u32 CONFIRM_BOTTOM_BMGS[2] = {UI::BMG_TT_START_RACE_BOTTOM, UI::BMG_TT_PRACTICE_SETTINGS_BOTTOM};

// Practice mode skips ghost select and shows the confirm page instead
static void LoadGhostSelectOrPracticeConfirm(Pages::Menu &page, PageId id, PushButton &button) {
    if (IsPracticeSelected() && Racedata::sInstance->menusScenario.settings.gamemode == MODE_TIME_TRIAL)
        id = static_cast<PageId>(ConfirmPage::id);
    page.LoadNextPageById(id, button);
}
kmCall(0x80840a00, LoadGhostSelectOrPracticeConfirm);

static const s32 END_BUTTON_QUIT = 1;
static const s32 END_BUTTON_REPLAY = 4;
static const s32 END_BUTTON_RANKING = 8;
static const u32 SCREEN_LAYOUT_COUNT = 4;

static PushButton *FindEndButton(Pages::RaceMenu &page, s32 buttonId) {
    for (u32 i = 0; i < page.buttonCount; ++i) {
        if (page.buttons[i].buttonId == buttonId)
            return &page.buttons[i];
    }
    return nullptr;
}

static void CopyButtonPosition(PushButton &button, const PushButton &from) {
    for (u32 i = 0; i < SCREEN_LAYOUT_COUNT; ++i) button.positionAndscale[i].position = from.positionAndscale[i].position;
}

static void HideReplayButton(Pages::TTEnd &page) {
    page.Pages::RaceMenu::OnInit();
    if (!IsEnabled())
        return;
    PushButton *replay = FindEndButton(page, END_BUTTON_REPLAY);
    PushButton *ranking = FindEndButton(page, END_BUTTON_RANKING);
    PushButton *quit = FindEndButton(page, END_BUTTON_QUIT);
    if (replay == nullptr || ranking == nullptr || quit == nullptr)
        return;
    CopyButtonPosition(*quit, *ranking);
    CopyButtonPosition(*ranking, *replay);
    replay->isHidden = true;
    replay->manipulator.inaccessible = true;
}
kmWritePointer(0x808bd940, HideReplayButton);

ChoicePage::ChoicePage(PageId prevPageId, const u32 *buttonBmgs, const u32 *bottomBmgs) : buttonBmgs(buttonBmgs), bottomBmgs(bottomBmgs) {
    this->onButtonClickHandler.subject = this;
    this->onButtonClickHandler.ptmf = &ChoicePage::OnButtonClick;
    this->onButtonSelectHandler.subject = this;
    this->onButtonSelectHandler.ptmf = &ChoicePage::OnButtonSelect;
    this->onBackPressHandler.subject = this;
    this->onBackPressHandler.ptmf = &ChoicePage::OnBackPress;

    this->externControlCount = 2;
    this->internControlCount = 0;
    this->hasBackButton = true;
    this->activePlayerBitfield = 1;
    this->playerBitfield = 1;
    this->controlSources = 2;
    this->prevPageId = prevPageId;
    this->titleBmg = UI::BMG_TIME_TRIALS;

    this->controlsManipulatorManager.Init(1, false);
    this->SetManipulatorManager(this->controlsManipulatorManager);
    this->controlsManipulatorManager.SetGlobalHandler(BACK_PRESS, this->onBackPressHandler, false, false);
}

ChoicePage::~ChoicePage() {
}

void ChoicePage::OnInit() {
    Pages::Menu::OnInit();
    this->titleText = &this->title;
    this->bottomText = &this->bottom;
    this->AddControl(2, this->title, 0);
    this->AddControl(3, this->bottom, 0);
    this->title.Load(0);
    this->bottom.Load();
}

UIControl *ChoicePage::CreateExternalControl(u32 controlId) {
    if (controlId >= 2)
        return nullptr;

    PushButton &button = this->buttons[controlId];
    this->AddControl(this->controlCount++, button, 0);
    button.Load(UI::buttonFolder, "GlobePadEasy", BUTTON_VARIANTS[controlId], this->activePlayerBitfield, 0, false);
    for (int i = 0; i < 4; ++i) button.positionAndscale[i].position.x += BUTTON_X_OFFSET;
    button.SetPosition(0.0f);
    button.buttonId = controlId;
    button.SetOnClickHandler(this->onButtonClickHandler, 0);
    button.SetOnSelectHandler(this->onButtonSelectHandler);
    button.SetMessage(this->buttonBmgs[controlId]);
    return &button;
}

UIControl *ChoicePage::CreateControl(u32 controlId) {
    return nullptr;
}

void ChoicePage::OnActivate() {
    Pages::Menu::OnActivate();
    this->title.SetMessage(this->titleBmg);
    this->SelectButton(this->buttons[0]);
    this->OnButtonSelect(this->buttons[0], 0);
}

void ChoicePage::BeforeEntranceAnimations() {
    Pages::Menu::BeforeEntranceAnimations();
    this->OnButtonSelect(this->buttons[0], 0);
}

void ChoicePage::OnButtonSelect(PushButton &button, u32 hudSlotId) {
    this->bottom.SetMessage(this->bottomBmgs[button.buttonId]);
}

void ChoicePage::OnBackPress(u32 hudSlotId) {
    this->LoadPrevPageWithDelayById(this->prevPageId, 0.0f);
}

SelectPage::SelectPage() : ChoicePage(PAGE_SINGLE_PLAYER_MENU, SELECT_BUTTON_BMGS, SELECT_BOTTOM_BMGS) {
}

void SelectPage::OnButtonClick(PushButton &button, u32 hudSlotId) {
    SetPracticeMode(button.buttonId == 1);
    this->LoadNextPageById(PAGE_CHARACTER_SELECT, button);
}

void SelectPage::OnBackPress(u32 hudSlotId) {
    SetPracticeMode(false);
    ChoicePage::OnBackPress(hudSlotId);
}

ConfirmPage::ConfirmPage() : ChoicePage(PAGE_COURSE_SELECT, CONFIRM_BUTTON_BMGS, CONFIRM_BOTTOM_BMGS) {
}

void ConfirmPage::OnButtonClick(PushButton &button, u32 hudSlotId) {
    if (button.buttonId == 0) {
        Racedata *racedata = Racedata::sInstance;
        SectionParams *params = SectionMgr::sInstance->sectionParams;
        const CourseId courseId = racedata->menusScenario.settings.courseId;
        params->ghostType = BEST_TIME;
        params->courseId = courseId;
        params->licenseId = RKSYS::Mgr::sInstance->curLicenseId;
        params->lastSelectedCourse = courseId;
        for (int i = 1; i < 4; ++i) racedata->menusScenario.players[i].playerType = PLAYER_NONE;
        this->ChangeSectionById(SECTION_TT, button);
        return;
    }

    UI::SettingsPanel *settingsPanel = UI::ExpSection::GetSection()->GetPulPage<UI::SettingsPanel>();
    settingsPanel->SetPage(Settings::SETTINGS_PAGE_TTPRACTICE);
    settingsPanel->prevPageId = static_cast<PageId>(ConfirmPage::id);
    this->LoadNextPageById(static_cast<PageId>(UI::SettingsPanel::id), button);
}

}  // namespace TTPractice
}  // namespace Pulsar
