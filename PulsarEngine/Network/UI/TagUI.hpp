#ifndef _PULSAR_TAG_UI_
#define _PULSAR_TAG_UI_

#include <Network/Tag/Tag.hpp>
#include <Settings/UI/RegionPage.hpp>

namespace Pulsar {
namespace UI {
class TagUI : public RegionPage {
public:
    static const PulPageId id = PULPAGE_TAG;
    static TagUI *active;
    ~TagUI() override {
        if (active == this)
            active = nullptr;
    }
    void OnInit() override;
    void OnUpdate() override;
    void OnDeactivate() override;
    PageId GetNextPage() const override;

private:
    u32 InitialChoice() override;
    u32 GetChoiceCount() const override;
    void SetRow(PushButton &button, u32 index) override;
    void Choose(u32 index) override;
    void Focus(u32 index) override;
    void Leave() override;
    void Preview() override;
    void SetPreviewMessage() override;
    CtrlMenuInstructionText description;
    const Tag::Definition *choices[RRTag::capacity + 1];
    u32 choiceCount;
    u32 focused;
    u32 previousZoom;
    float previousLatitude;
    float previousLongitude;
    Mii previousMii;
    bool hadMii;
};
}  // namespace UI
}  // namespace Pulsar

#endif
