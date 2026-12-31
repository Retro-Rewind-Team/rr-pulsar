#include <Network/UI/TagUnlock.hpp>
#include <Network/Ranking.hpp>
#include <Driver/CustomCharacters.hpp>
#include <SlotExpansion/UI/ExpansionUIMisc.hpp>
#include <MarioKartWii/GlobalFunctions.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <core/nw4r/lyt/TextBox.hpp>

namespace Pulsar {
namespace UI {

wchar_t TagUnlock::eventNames[][16] = {L"Firestarter", L"Leafstruck", L"Summit Showdown", L"Horizon", L"Sunblossom", L"Earthbound"};

bool TagUnlock::ShowPending(const Page &page) {
    if (page.currentState != STATE_ACTIVE || page.updateState)
        return false;
    switch (page.pageId) {
        case PAGE_WFC_MAIN:
        case PAGE_CHARACTER_SELECT:
        case PAGE_CUP_SELECT:
        case PAGE_COURSE_SELECT:
            break;
        default:
            return false;
    }
    ExpSection &section = *ExpSection::GetSection();
    TagUnlock *unlock = section.GetPulPage<TagUnlock>();
    if (!unlock || !Tag::NextUnlock(unlock->tag))
        return false;
    ExpSection::AddPageLayerAnimatedReturnTopLayer(section, id, 0);
    return true;
}

void TagUnlock::OnInit() {
    Tag::Refresh();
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
    Text::Info info;
    lyt::TextBox *title = static_cast<lyt::TextBox *>(name.layout.GetPaneByName("text"));
    if (!tag) {
        title->fontSizeX = 29.0f;
        title->color1[0] = title->color1[1] = ut::Color(255, 255, 255, 255);
        wchar_t unlocked[] = L"Character Unlocked!";
        wchar_t outfit[] = L"Mii Outfit C";
        wchar_t milestone[] = L"Reached 30000 VR";
        info.strings[0] = unlocked;
        heading.SetMessage(BMG_TEXT, &info);
        info.strings[0] = outfit;
        name.SetMessage(BMG_TEXT, &info);
        info.strings[0] = milestone;
        requirement.SetMessage(BMG_TEXT, &info);
        return;
    }

    heading.SetMessage(BMG_TAG_UNLOCKED);
    u32 length = 0;
    while (length < 32 && tag->text[length]) ++length;
    title->fontSizeX = length > 17 ? 490.0f / length : 29.0f;
    Tag::Show(name, "text", *tag);

    wchar_t detail[TagUnlock::detailLength];
    const u32 bmg = GetRequirement(*tag, info, detail);
    wchar_t track[0x100];
    if (tag->UsesTrack()) {
        const wchar_t *src = GetCustomMsg(info.bmgToPass[0]);
        u32 length = 0;
        bool hasWhite = false;
        while (src && *src) {
            const u32 count = *src == 0x1a ? (src[1] >> 8) / sizeof(wchar_t) : 1;
            if (!count || length + count >= sizeof(track) / sizeof(track[0]))
                break;
            memcpy(track + length, src, count * sizeof(wchar_t));
            if (*src == 0x1a && src[1] == 0x0800 && src[2] == 1 && src[3] == 2) {
                track[length + 3] = 0;  // Use the popup text color in place of white.
                hasWhite = true;
            }
            length += count;
            src += count;
        }
        if (hasWhite && !*src) {
            track[length] = L'\0';
            info.bmgToPass[0] = BMG_TEXT;
            info.strings[0] = track;
        }
    }
    requirement.SetMessage(bmg, &info);
}

u32 TagUnlock::GetRequirement(const Tag::Definition &tag, Text::Info &info, wchar_t *detail) {
    info.intToPass[0] = tag.threshold;
    info.intToPass[1] = tag.slot;
    if (tag.rule >= Tag::ITEM_RAIN_RACES) {
        static const wchar_t *const requirements[Tag::modeCount] = {
            L"Play %u Item Rain races.", L"Play %u Online Time Trial races.", L"Play %u 200cc races.", L"Play %u CT races.", L"Play %u Royale races."};
        swprintf(detail, detailLength, requirements[tag.rule - Tag::ITEM_RAIN_RACES], tag.threshold);
        info.strings[0] = detail;
        return BMG_TEXT;
    }
    if (tag.rule == Tag::VR_PLACEMENT)
        return BMG_TAG_VR_REQUIREMENT;
    if (tag.rule == Tag::VEHICLE_WINS) {
        info.bmgToPass[0] = GetVehicleBMGId(static_cast<KartId>(tag.character));
        return (tag.threshold == 1 ? BMG_TAG_VEHICLE_SINGLE : BMG_TAG_VEHICLE) + 1;
    }
    if (tag.UsesFriendCode()) {
        const u64 fc = tag.FriendCode();
        swprintf(detail, 16, L"%04d-%04d-%04d", static_cast<u32>(fc / 100000000), static_cast<u32>(fc / 10000 % 10000), static_cast<u32>(fc % 10000));
        info.strings[0] = detail;
    } else if (tag.UsesVehicle()) {
        info.bmgToPass[0] = GetVehicleBMGId(static_cast<KartId>(tag.character));
    } else if (tag.UsesTrack()) {
        info.bmgToPass[0] = GetTrackBMGId(static_cast<PulsarId>(PULSARID_FIRSTCT + tag.TrackIndex()), true);
        if (tag.rule == Tag::STAFF_GHOST)
            return BMG_TAG_GHOST_MODE + tag.mode;
    } else if (tag.rule == Tag::RANKING_BADGE) {
        if (tag.threshold >= Ranking::EVENT_BADGE_FIRST) {
            info.bmgToPass[0] = BMG_TEXT;
            info.strings[0] = eventNames[tag.threshold - Ranking::EVENT_BADGE_FIRST];
        } else {
            info.bmgToPass[0] = BMG_TAG_BADGE_NAME + tag.threshold - Ranking::SPECIAL_BADGE_FIRST;
        }
    } else if (tag.rule == Tag::CHARACTER_WINS || tag.rule == Tag::SLOT_RACES || tag.rule == Tag::FAVORITE_CHARACTER || tag.rule == Tag::CHARACTER_EVENTS) {
        if (tag.character == Driver::CHARACTER_COUNT) {
            static wchar_t mii[] = L"Mii";
            info.bmgToPass[0] = BMG_TEXT;
            info.strings[0] = mii;
        } else {
            info.bmgToPass[0] = GetCharacterBMGId(static_cast<CharacterId>(tag.character), true);
        }
    }
    if ((tag.rule == Tag::ALL_TIMES || tag.rule == Tag::ALL_GHOSTS) && tag.mode)
        return BMG_TAG_CT_TIMES + tag.rule - Tag::ALL_TIMES;
    if (tag.rule >= Tag::LICENSE_CODE)
        return BMG_TAG_STATS + tag.rule - Tag::LICENSE_CODE;
    if (tag.rule == Tag::LOSE_TO_PLAYER)
        return BMG_TAG_REQUIREMENT + tag.rule;
    return (tag.threshold == 1 ? BMG_TAG_REQUIREMENT_SINGLE : BMG_TAG_REQUIREMENT) + tag.rule;
}

void TagUnlock::Continue(u32) {
    Tag::AcknowledgeUnlock(tag);
    EndStateAnimated(0, 0.0f);
}

}  // namespace UI
}  // namespace Pulsar
