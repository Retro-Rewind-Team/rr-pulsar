#include <Network/UI/TagUI.hpp>
#include <Network/UI/TagUnlock.hpp>
#include <core/nw4r/lyt/TextBox.hpp>

namespace Pulsar {
namespace UI {

const Tag::Definition TagUI::lockedTag = {0, 0, 0xffffff, 0, 0, {}, L"???"};

void TagUI::OnInit() {
    InitControlGroup(rowCount + 5);
    InitRows(BMG_TAG_BUTTON);
    AddControl(rowCount + 4, description, 0);
    description.Load();
}

u32 TagUI::InitialChoice() {
    Tag::Refresh();
    choices[0] = nullptr;
    bool unlocked[RRUnlock::capacity];
    firstLocked = 1;
    focused = 0;
    const Tag::Definition *selected = Tag::Selected();
    for (u32 i = 0; i < Tag::count; ++i) {
        const Tag::Definition &tag = Tag::tags[i];
        unlocked[i] = Tag::IsUnlocked(tag.id);
        if (unlocked[i]) {
            if (&tag == selected)
                focused = firstLocked;
            choices[firstLocked++] = &tag;
        }
    }
    u32 next = firstLocked;
    for (u32 i = 0; i < Tag::count; ++i) {
        if (!unlocked[i])
            choices[next++] = &Tag::tags[i];
    }
    Focus(focused);
    return focused;
}

u32 TagUI::GetChoiceCount() const {
    return Tag::count + 1;
}

void TagUI::SetRow(PushButton &button, u32 index) {
    const Tag::Definition *tag = index < firstLocked ? choices[index] : &lockedTag;
    if (tag) {
        Text::Info info;
        wchar_t text[33] = {};
        if (tag->rule == Tag::VR_PLACEMENT)
            info.intToPass[0] = tag->placement;
        else
            memcpy(text, tag->text, sizeof(tag->text));
        info.strings[0] = text;
        button.SetMessage(tag->rule == Tag::VR_PLACEMENT ? BMG_TAG_VR_PLACEMENT : BMG_TEXT, &info);
    } else {
        button.SetMessage(BMG_TAG_SHOW_COUNTRY);
    }

    lyt::TextBox *label = static_cast<lyt::TextBox *>(button.layout.GetPaneByName("text"));
    const u32 color = tag ? tag->color : 0xffffff;
    label->color1[0] = label->color1[1] = ut::Color(color >> 16, color >> 8, color, 255);
    ResetMatColor(button.layout.GetPaneByName("text_light_01"), 0xeeeeee00);
}

void TagUI::OnUpdate() {
    for (u32 i = 0; i < rowCount && firstRow + i < GetChoiceCount(); ++i) {
        // Focus changes rebind the gold animation.
        lyt::TextBox *text = static_cast<lyt::TextBox *>(buttons[i].layout.GetPaneByName("text"));
        if (text->material->animLinkList.GetSize())
            text->material->UnbindAllAnimation();

        const ut::Color &color = text->color1[0];
        const bool dark = 299 * color.r + 587 * color.g + 114 * color.b < 140000;
        ResetMatColor(text, dark ? 0xb0b0b000 : 0x69696900);
    }
}

void TagUI::SetPreviewMessage() {
    if (focused) {
        const Tag::Definition &tag = focused < firstLocked ? *choices[focused] : lockedTag;
        Tag::Show(miiName, "user_id", tag);
        Tag::Show(miiName, "user_id_shadow", tag);
    } else {
        Tag::ClearColor(miiName, true);
        RegionPage::SetPreviewMessage();
    }
}

void TagUI::Focus(u32 index) {
    focused = index;
    Text::Info info;
    wchar_t detail[TagUnlock::detailLength];
    const u32 bmg = index ? TagUnlock::GetRequirement(*choices[index], info, detail) : BMG_TAG_COUNTRY_HINT;
    description.SetMessage(bmg, &info);
    if (ready)
        SetPreviewMessage();
}

void TagUI::Choose(u32 index) {
    if (index >= firstLocked)
        return;
    Tag::Select(index ? choices[index]->id : 0);
    Leave();
}

}  // namespace UI
}  // namespace Pulsar
