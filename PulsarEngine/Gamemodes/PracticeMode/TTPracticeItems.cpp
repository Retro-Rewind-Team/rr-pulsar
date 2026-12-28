#include <kamek.hpp>
#include <core/rvl/PAD.hpp>
#include <Gamemodes/PracticeMode/TTPracticeInternal.hpp>
#include <MarioKartWii/Input/ControllerHolder.hpp>
#include <MarioKartWii/Item/ItemManager.hpp>
#include <MarioKartWii/Item/Obj/Kumo.hpp>

namespace Pulsar {
namespace TTPractice {

static const u16 INPUT_ITEM_USE = 0x4;
static const u32 ITEM_OBJ_KILLED = 0x1;
static const u32 ITEM_OBJ_UNAVAILABLE = 0xc0;
static const s32 TC_STRIKE_TIMER = 600;

static Item::ObjKumo *FindActiveThunderCloud(const Item::Player &player) {
    const Item::ObjHolder &holder = Item::Manager::sInstance->itemObjHolders[OBJ_THUNDER_CLOUD];
    if (holder.itemObj == nullptr)
        return nullptr;

    for (u32 i = 0; i < holder.capacity; ++i) {
        Item::Obj *obj = holder.itemObj[i];
        if (obj == nullptr || (obj->bitfield74 & ITEM_OBJ_KILLED) != 0 || (obj->bitfield78 & ITEM_OBJ_UNAVAILABLE) != 0)
            continue;
        Item::ObjKumo *cloud = static_cast<Item::ObjKumo *>(obj);
        if (cloud->player == &player && cloud->strikeTimer < TC_STRIKE_TIMER)
            return cloud;
    }
    return nullptr;
}

static bool IsItemUseHeld(Item::Player &player) {
    return (player.GetControllerHolder().inputStates[0].buttonActions & INPUT_ITEM_USE) != 0;
}

static bool IsItemUsePressed(Item::Player &player) {
    Input::ControllerHolder &holder = player.GetControllerHolder();
    return (holder.inputStates[0].buttonActions & ~holder.inputStates[1].buttonActions & INPUT_ITEM_USE) != 0;
}

static s8 GetWiiWheelDirection(PlayerState &state, u16 buttons) {
    const bool isHeld = (buttons & WHEEL_PRACTICE_BUTTON) != 0;
    const bool isTap = !isHeld && state.itemTimer != 0 && state.itemTimer < RESPAWN_HOLD_FRAMES;
    UpdateHoldTimer(state.itemTimer, isHeld);
    return isTap ? 1 : 0;
}

// Wii Wheel: tap minus. Nunchuck: D-pad left/right. Classic/GCN: right stick left/right, once per flick
static s8 GetWheelDirection(Item::Player &player) {
    PlayerState &state = playerStates[player.hudSlotId];
    Input::ControllerHolder &holder = player.GetControllerHolder();
    if (holder.curController != nullptr && holder.curController->GetType() == WHEEL) {
        state.stickDirection = 0;
        return GetWiiWheelDirection(state, holder.uiinputStates[0].rawButtons);
    }
    if (holder.curController != nullptr && holder.curController->GetType() == NUNCHUCK) {
        state.stickDirection = 0;
        const u16 pressed = holder.uiinputStates[0].rawButtons & ~holder.uiinputStates[1].rawButtons;
        if ((pressed & WPAD::WPAD_BUTTON_LEFT) != 0)
            return -1;
        if ((pressed & WPAD::WPAD_BUTTON_RIGHT) != 0)
            return 1;
        return 0;
    }

    s8 direction = 0;
    float x, y;
    if (GetRightStick(player, x, y) && !IsRespawnStickHeld(x, y)) {
        if (x <= -STICK_THRESHOLD)
            direction = -1;
        else if (x >= STICK_THRESHOLD)
            direction = 1;
    }
    if (direction == state.stickDirection)
        return 0;
    state.stickDirection = direction;
    return direction;
}

static void UpdateItemWheel(Item::Player &player) {
    PlayerState &state = playerStates[player.hudSlotId];
    const bool isEmpty = player.inventory.currentItemId == ITEM_NONE;
    if (isEmpty)
        state.stickDirection = 0;

    const s8 direction = GetWheelDirection(player);
    if (direction != 0)
        state.itemIdx = (state.itemIdx + ITEM_COUNT + direction) % ITEM_COUNT;

    // Golden and triple mushrooms refill on the next item press, the others refill as soon as they are used
    const ItemId item = ITEM_WHEEL_ITEMS[state.itemIdx];
    const bool refillsOnPress = item == GOLDEN_MUSHROOM || item == TRIPLE_MUSHROOM;
    if (!isEmpty || !refillsOnPress)
        state.canRefillOnUse = false;
    else if (!IsItemUseHeld(player))
        state.canRefillOnUse = true;

    const bool refill = isEmpty && (!refillsOnPress || (state.canRefillOnUse && IsItemUsePressed(player)));
    const bool isFirstItem = isEmpty && !state.hasGrantedItem;
    if (direction == 0 && !refill && !isFirstItem)
        return;
    if (item == THUNDER_CLOUD && FindActiveThunderCloud(player) != nullptr)
        return;

    player.inventory.SetItem(item, false);
    player.bitfield |= 0x2;
    state.hasGrantedItem = true;
    state.canRefillOnUse = false;
}


// Item Cycler: hold Y and press left/right to change the held item.
static void UpdateItemCycler(Item::Player &player) {
    if (!player.isHuman || player.isRemote || player.hudSlotId >= 4)
        return;

    Input::ControllerHolder &holder = player.GetControllerHolder();
    if (holder.curController == nullptr)
        return;

    u16 yButton = 0;
    u16 leftButton = 0;
    u16 rightButton = 0;

    switch (holder.curController->GetType()) {
        case GCN:
            yButton = PAD::PAD_BUTTON_Y;
            leftButton = PAD::PAD_BUTTON_LEFT;
            rightButton = PAD::PAD_BUTTON_RIGHT;
            break;

        case CLASSIC:
            yButton = WPAD::WPAD_CL_BUTTON_Y;
            leftButton = WPAD::WPAD_CL_BUTTON_LEFT;
            rightButton = WPAD::WPAD_CL_BUTTON_RIGHT;
            break;

        default:
            return;
    }

    const u16 buttons = holder.inputStates[0].buttonRaw;
    const u16 previous = holder.inputStates[1].buttonRaw;
    const u16 pressed = buttons & ~previous;

    if ((buttons & yButton) == 0)
        return;

    const bool left = (pressed & leftButton) != 0;
    const bool right = (pressed & rightButton) != 0;

    if (!left && !right)
        return;

    const u32 currentId = static_cast<u32>(player.inventory.currentItemId);
    if (currentId >= 19 && currentId != static_cast<u32>(ITEM_NONE))
        return;

    const u32 nextId = currentId == static_cast<u32>(ITEM_NONE)
        ? (left ? 18 : 0)
        : (left ? (currentId + 18) % 19 : (currentId + 1) % 19);

    player.inventory.SetItem(static_cast<ItemId>(nextId), false);
    player.bitfield |= 0x2;
}

static void UpdateItemPlayer(Item::Player &player) {
    const bool isPracticePlayer = IsPracticePlayer(player);
    const bool hadThunderCloud = isPracticePlayer && FindActiveThunderCloud(player) != nullptr;
    player.Update();
    if (!isPracticePlayer) {
        UpdateItemCycler(player);
        return;
    }

    // Pressing the item button under a thunder cloud makes it strike right away
    if (hadThunderCloud && IsItemUsePressed(player)) {
        Item::ObjKumo *cloud = FindActiveThunderCloud(player);
        if (cloud != nullptr)
            cloud->strikeTimer = TC_STRIKE_TIMER - 1;
    }
    UpdateRespawn(player);
    UpdateItemWheel(player);
    UpdateObjectFreezeToggle(player);
}
kmCall(0x8079994c, UpdateItemPlayer);

}  // namespace TTPractice
}  // namespace Pulsar
