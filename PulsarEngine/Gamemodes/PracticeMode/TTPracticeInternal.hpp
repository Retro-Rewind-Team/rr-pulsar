#ifndef _PULSAR_TTPRACTICE_INTERNAL_
#define _PULSAR_TTPRACTICE_INTERNAL_

#include <Gamemodes/PracticeMode/TTPractice.hpp>
#include <MarioKartWii/Item/ItemPlayer.hpp>
#include <core/rvl/WPAD.hpp>

namespace Pulsar {
namespace TTPractice {

static const u32 ITEM_COUNT = 7;
static const float STICK_THRESHOLD = 0.5f;
static const u16 RESPAWN_HOLD_FRAMES = 30;
static const u16 WHEEL_PRACTICE_BUTTON = WPAD::WPAD_BUTTON_MINUS;
static const u16 WHEEL_LOAD_BUTTON = WPAD::WPAD_BUTTON_1;
static const u16 WHEEL_SAVE_BUTTON = WPAD::WPAD_BUTTON_2;

bool IsPracticeSelected();

struct SavedRaceProgress {
    u16 checkpoint;
    float raceCompletion;
    float raceCompletionMax;
    float firstKcpLapCompletion;
    float nextCheckpointLapCompletion;
    float nextCheckpointLapCompletionMax;
    u16 currentLap;
    u8 maxLap;
    u8 currentKCP;
    u8 maxKCP;
};

struct PlayerState {
    u32 itemIdx;
    s8 stickDirection;
    bool hasGrantedItem;
    bool canRefillOnUse;
    bool hasSavedRespawn;
    u16 saveTimer;
    u16 loadTimer;
    u16 freezeTimer;
    u16 itemTimer;
    Vec3 savedPosition;
    Quat savedRotation;
    SavedRaceProgress savedProgress;
};

extern const ItemId ITEM_WHEEL_ITEMS[ITEM_COUNT];
extern PlayerState playerStates[4];

bool IsPracticePlayer(const Item::Player &player);
bool GetRightStick(Item::Player &player, float &x, float &y);
bool IsRespawnStickHeld(float x, float y);
void UpdateRespawn(Item::Player &player);
bool UpdateHoldTimer(u16 &timer, bool isHeld);
void UpdateObjectFreezeToggle(Item::Player &player);

}  // namespace TTPractice
}  // namespace Pulsar

#endif
