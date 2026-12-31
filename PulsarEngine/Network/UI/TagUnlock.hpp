#ifndef _PULSAR_TAG_UNLOCK_
#define _PULSAR_TAG_UNLOCK_

#include <Network/Tag/Tag.hpp>
#include <UI/UI.hpp>

namespace Pulsar {
namespace UI {
class TagUnlock : public Page {
public:
    static const PulPageId id = PULPAGE_TAGUNLOCK;
    static const u32 detailLength = 64;
    static u32 GetRequirement(const Tag::Definition &tag, Text::Info &info, wchar_t *detail);
    static bool ShowPending(const Page &page);
    void OnInit() override;
    void OnActivate() override;
    void Continue(u32 hudSlotId);

private:
    static wchar_t eventNames[][16];
    const Tag::Definition *tag;
    PageManipulatorManager manipulator;
    PtmfHolder_1A<TagUnlock, void, u32> onContinue;
    MiiGroup player;
    LayoutUIControl backdrop;
    LayoutUIControlScaleFade portrait;
    LayoutUIControlScaleFade heading;
    LayoutUIControlScaleFade name;
    LayoutUIControlScaleFade requirement;
    LayoutUIControlScaleFade prompt;
};
}  // namespace UI
}  // namespace Pulsar

#endif
