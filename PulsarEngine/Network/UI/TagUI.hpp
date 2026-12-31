#ifndef _PULSAR_TAG_UI_
#define _PULSAR_TAG_UI_

#include <Network/Tag/Tag.hpp>
#include <Settings/UI/RegionPage.hpp>

namespace Pulsar {
namespace UI {
class TagUI : public RegionPage {
public:
    static const PulPageId id = PULPAGE_TAG;
    void OnInit() override;
    void OnUpdate() override;

private:
    u32 InitialChoice() override;
    u32 GetChoiceCount() const override;
    void SetRow(PushButton &button, u32 index) override;
    void Choose(u32 index) override;
    void Focus(u32 index) override;
    void SetPreviewMessage() override;
    CtrlMenuInstructionText description;
    const Tag::Definition *choices[RRUnlock::capacity + 1];
    static const Tag::Definition lockedTag;
    u32 firstLocked;
    u32 focused;
};
}  // namespace UI
}  // namespace Pulsar

#endif
