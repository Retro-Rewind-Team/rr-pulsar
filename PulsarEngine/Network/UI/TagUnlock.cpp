#include <Network/UI/TagUnlock.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <core/nw4r/lyt/TextBox.hpp>

namespace Pulsar {
namespace UI {

bool TagUnlock::ShowPending(const Page &page) {
    if (page.currentState != STATE_ACTIVE || page.updateState)
        return false;
    switch (page.pageId) {
        case PAGE_WFC_MAIN:
        case PAGE_SINGLE_PLAYER_MENU:
        case PAGE_MULTIPLAYER_MENU:
        case PAGE_CHARACTER_SELECT:
        case PAGE_CUP_SELECT:
        case PAGE_COURSE_SELECT:
        case PAGE_GHOST_SELECT:
            break;
        default:
            return false;
    }
    ExpSection &section = *ExpSection::GetSection();
    TagUnlock *unlock = section.GetPulPage<TagUnlock>();
    if (!unlock)
        return false;
    unlock->tag = Tag::NextUnlock();
    if (!unlock->tag)
        return false;
    ExpSection::AddPageLayerAnimatedReturnTopLayer(section, id, 0);
    return true;
}

void TagUnlock::OnInit() {
    manipulator.Init(1, false);
    SetManipulatorManager(manipulator);
    onContinue.subject = this;
    onContinue.ptmf = &TagUnlock::Continue;
    manipulator.SetGlobalHandler(FORWARD_PRESS, onContinue, false);

    static const char *noAnims[] = {nullptr};
    InitControlGroup(6);
    AddControl(0, backdrop, 0);
    ControlLoader background(&backdrop);
    background.Load("message_window", "BlackBack", "BlackBack", noAnims);

    AddControl(1, portrait, 0);
    ControlLoader icon(&portrait);
    icon.Load("control", "TeamMii", "Mii0", noAnims);
    player.Init(1, 0x4, nullptr);

    // Keep one frame around the three independently styled lines.
    LayoutUIControl *lines[] = {&heading, &name, &requirement};
    for (u32 i = 0; i < 3; ++i) {
        LayoutUIControl &line = *lines[i];
        AddControl(2 + i, line, 0);
        ControlLoader loader(&line);
        loader.Load("message_window", "MessageWindowHalf", "MessageWindowHalfPopup", noAnims);
        line.positionAndscale[1].position.y = 0.0f;
        if (i != 0)
            line.SetPaneVisibility("fukidashi_null", false);
        lyt::TextBox *text = static_cast<lyt::TextBox *>(line.layout.GetPaneByName("text"));
        text->fontSizeX = i == 1 ? 29.0f : i == 0 ? 21.0f : 16.0f;
        text->fontSizeY = text->fontSizeX * 1.2f;
        text->trans.y = 48.0f - 48.0f * i;
    }
    Text::Info info;
    info.strings[0] = L"You unlocked a new Tag!";
    heading.SetMessage(BMG_TEXT, &info);

    AddControl(5, prompt, 0);
    ControlLoader button(&prompt);
    button.Load("message_window", "OKKey", "OKKeyPopup", noAnims);
    portrait.positionAndscale[1].position.x = 0.0f;
    portrait.positionAndscale[1].position.y = 137.0f;
    portrait.positionAndscale[1].scale.x = portrait.positionAndscale[1].scale.z = 1.0f;
    prompt.positionAndscale[1].position.x = 0.0f;
    prompt.positionAndscale[1].position.y = -120.0f;
}

void TagUnlock::OnActivate() {
    manipulator.activeLocalPlayerBitfield = 1;
    RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    player.LoadStoreMii(0, &save.licenses[save.curLicenseId].createID);
    portrait.isHidden = player.GetMii(0) == nullptr;
    if (!portrait.isHidden) {
        portrait.SetMiiPane("chara", player, 0, 2);
        portrait.SetMiiPane("chara_shadow", player, 0, 2);
    }
    PlaySound(SOUND_ID_UNLOCKED, -1);
    u32 length = 0;
    while (length < 32 && tag->text[length]) ++length;
    lyt::TextBox *title = static_cast<lyt::TextBox *>(name.layout.GetPaneByName("text"));
    title->fontSizeX = length > 17 ? 490.0f / length : 29.0f;
    Tag::Show(name, "text", *tag);

    static const wchar_t *characters[] = {L"Mario", L"Baby Peach", L"Waluigi", L"Bowser", L"Baby Daisy", L"Dry Bones", L"Baby Mario", L"Luigi", L"Toad", L"Donkey Kong", L"Yoshi", L"Wario",
        L"Baby Luigi", L"Toadette", L"Koopa Troopa", L"Daisy", L"Peach", L"Birdo", L"Diddy Kong", L"King Boo", L"Bowser Jr.", L"Dry Bowser", L"Funky Kong", L"Rosalina", L"Mii"};
    static const wchar_t *conditions[] = {L"Races as %ls: %u", L"Time Trial trophies: %u", L"Reached %u VR", L"Custom character races: %u", L"%ls (slot %u) races: %u", L"Wins as %ls: %u",
        L"Races finished: %u", L"Race wins: %u", L"Podium finishes: %u", L"Reached %u BR", L"Custom track trophies: %u"};
    static_assert(sizeof(characters) / sizeof(*characters) == Driver::CHARACTER_COUNT + 1, "Tag characters");
    static_assert(sizeof(conditions) / sizeof(*conditions) == Tag::CT_TROPHIES + 1, "Tag conditions");
    wchar_t message[64];
    const wchar_t *format = conditions[tag->rule];
    if (tag->rule == Tag::SLOT_RACES)
        swprintf(message, 64, format, characters[tag->character], tag->slot, tag->threshold);
    else if (tag->rule == Tag::CHARACTER_RACES || tag->rule == Tag::CHARACTER_WINS)
        swprintf(message, 64, format, characters[tag->character], tag->threshold);
    else
        swprintf(message, 64, format, tag->threshold);
    Text::Info info;
    info.strings[0] = message;
    requirement.SetMessage(BMG_TEXT, &info);
}

void TagUnlock::Continue(u32) {
    Tag::AcknowledgeUnlock(*tag);
    EndStateAnimated(0, 0.0f);
}

}  // namespace UI
}  // namespace Pulsar
