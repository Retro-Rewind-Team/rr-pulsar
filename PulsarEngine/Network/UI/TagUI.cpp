#include <Network/UI/TagUI.hpp>
#include <MarioKartWii/3D/GlobeMgr.hpp>

namespace Pulsar {
namespace UI {

TagUI *TagUI::active;
wchar_t TagUI::label[] = {0x001a, 0x0800, 0x0000, 0x0055, L'T', L'a', L'g', L's', 0};

void TagUI::OnInit() {
    RegionPage::OnInit();
    Text::Info info;
    info.strings[0] = label;
    titleText.SetMessage(BMG_TEXT, &info);
}

u32 TagUI::InitialChoice() {
    active = this;
    Tag::Refresh();
    choices[0] = nullptr;
    choiceCount = 1;
    focused = 0;
    const Tag::Definition *selected = Tag::Selected();
    for (u32 i = 0; i < Tag::count; ++i) {
        const Tag::Definition &tag = Tag::tags[i];
        if (Tag::IsUnlocked(tag.id)) {
            if (&tag == selected)
                focused = choiceCount;
            choices[choiceCount++] = &tag;
        }
    }
    return focused;
}

u32 TagUI::GetChoiceCount() const {
    return choiceCount;
}

void TagUI::SetRow(PushButton &button, u32 index) {
    Text::Info info;
    wchar_t text[33] = {};
    if (index)
        memcpy(text, choices[index]->text, sizeof(choices[index]->text));
    info.strings[0] = text;
    if (!index)
        info.strings[0] = L"Show country";
    button.SetMessage(BMG_TEXT, &info);
}

void TagUI::Preview() {
    const GlobeMgr &globe = *GlobeMgr::sInstance;
    previousZoom = globe.zoomState;
    previousLatitude = globe.earthmodel->latitudeOffset + 30.0f;
    previousLongitude = globe.earthmodel->longitude;
    hadMii = globe.globeMii->mii.isLoaded;
    if (hadMii)
        previousMii = globe.globeMii->mii;
    RegionPage::Preview();
}

void TagUI::SetPreviewMessage() {
    if (focused) {
        Tag::Show(miiName, "user_id", *choices[focused]);
        Tag::Show(miiName, "user_id_shadow", *choices[focused]);
    } else {
        Tag::ClearColor(miiName);
        RegionPage::SetPreviewMessage();
    }
}

void TagUI::Focus(u32 index) {
    focused = index;
    if (ready)
        SetPreviewMessage();
}

void TagUI::Choose(u32 index) {
    Tag::Select(index ? choices[index]->id : 0);
    Leave();
}

void TagUI::Leave() {
    leaving = true;
    EndStateAnimated(1, 0.0f);
}

PageId TagUI::GetNextPage() const {
    return static_cast<PageId>(PULPAGE_SETTINGSPAGESELECT);
}

void TagUI::OnDeactivate() {
    active = nullptr;
    GlobeMgr *globe = GlobeMgr::sInstance;
    if (ready && globe && globe->earthmodel) {
        globe->ResetGlobeMii();
        if (hadMii)
            globe->SetMii(previousMii);
        globe->SetPosition(previousZoom, previousLatitude, previousLongitude);
    }
    RegionPage::OnDeactivate();
}

}  // namespace UI
}  // namespace Pulsar
