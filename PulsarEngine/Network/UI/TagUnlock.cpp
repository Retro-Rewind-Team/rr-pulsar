#include <Network/UI/TagUnlock.hpp>
#include <Network/Ranking.hpp>
#include <MarioKartWii/GlobalFunctions.hpp>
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
    heading.SetMessage(BMG_TAG_UNLOCKED);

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

    Text::Info info;
    const u32 bmg = GetRequirement(*tag, info);
    requirement.SetMessage(bmg, &info);
}

u32 TagUnlock::GetRequirement(const Tag::Definition &tag, Text::Info &info) {
    info.intToPass[0] = tag.threshold;
    info.intToPass[1] = tag.slot;
    if (tag.rule == Tag::RANKING_BADGE)
        info.bmgToPass[0] = BMG_TAG_BADGE_NAME + tag.threshold - Ranking::SPECIAL_BADGE_FIRST;
    else if (tag.rule == Tag::CHARACTER_RACES || tag.rule == Tag::CHARACTER_WINS || tag.rule == Tag::SLOT_RACES)
        info.bmgToPass[0] = GetCharacterBMGId(static_cast<CharacterId>(tag.character), true);
    return (tag.threshold == 1 ? BMG_TAG_REQUIREMENT_SINGLE : BMG_TAG_REQUIREMENT) + tag.rule;
}

void TagUnlock::Continue(u32) {
    Tag::AcknowledgeUnlock(*tag);
    EndStateAnimated(0, 0.0f);
}

}  // namespace UI
}  // namespace Pulsar
