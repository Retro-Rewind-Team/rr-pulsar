#include <kamek.hpp>
#include <MarioKartWii/UI/Page/Menu/GPClassSelect.hpp>
#include <RetroRewindChannel.hpp>
#include <UI/UI.hpp>

namespace Pulsar {

void LoadGrandPrixClassMovie(Pages::Menu *page, char **, bool isVisible) {
    if (IsNewChannel())
        return;
    static char *movie = "thp/button/class.thp";
    page->LoadMovies(&movie, isVisible);
}
kmCall(0x8083F870, LoadGrandPrixClassMovie);

static const u32 CLASS_BUTTON_COUNT = 4;
static const u32 CLASS_BUTTON_IDS[CLASS_BUTTON_COUNT] = {3, 2, 5, 4};

static void SetClassButtons(Pages::GPClassSelect *page, u32 hudSlotId) {
    const u32 count = page->externControlCount;
    const u32 start = CLASS_BUTTON_COUNT - count;
    for (u32 i = 0; i < count; ++i) {
        PushButton &button = *page->externControls[i];
        button.buttonId = CLASS_BUTTON_IDS[start + i];
        button.SetMessage(button.buttonId + UI::BMG_GP_CLASS_BUTTONS);
        if (button.IsSelected())
            static_cast<Pages::Menu *>(page)->OnExternalButtonSelect(button, hudSlotId);
    }
}

void InitializeReversedGPClassButtons(Pages::GPClassSelect *page) {
    page->Pages::Menu::OnControlsInitialized();
    SetClassButtons(page, 0);
}
kmWritePointer(0x808D9418, InitializeReversedGPClassButtons);

static void HideClassSwitch(Pages::GPClassSelect *page) {
    page->Pages::GPClassSelect::OnActivate();
    page->switchImage.isHidden = true;
}
kmWritePointer(0x808D93C8, HideClassSwitch);

kmWritePointer(0x808D9414, 0x80625D9C);

}  // namespace Pulsar
