#ifndef _ITEMOBJVARIANTS_
#define _ITEMOBJVARIANTS_
#include <kamek.hpp>
#include <MarioKartWii/Item/Obj/ItemObj.hpp>

namespace Item {
class ObjMiddle;
class ObjHolder;
class Player;

// throw behind, forward, dropping counts as a special cased behind throw
class ObjThrowable : public ObjMiddle {  // this has a vtable but it doesn't inherit anything, it's one of the myriad of copies of Obj's vtable
public:
    void OnFinishThrow();  // 807b6910
    // height also depends on speed because the game appears to try to keep time as a constant (for a given height)
    void SetInitialPositionImpl(PlayerObj &playerObj, u32 groundEffectDelay, bool isThrow, float speed, float throwHeight, float dropHeight);  // 807b7104
    void UpdateThrownMovement(float gravity, float drag, float bounceFactor);  // 807b7570 flying, bouncing and landing
    float delayBeforeGroundEffect;  // 0x1a0 puff of smoke, small ground reaction, bomb standing up etc...
};  // 0x1a4

class ObjTargeting : public ObjMiddle {
public:
    // vtable 808d2280
    void UpdateRouteMovement(u32 unk0, u32 unk1, float unk2, float unk3);  // 807b4d2c follows the item route spline

    float delayBeforeGroundEffect;  // 0x1a0 puff of smoke, small ground reaction, bomb standing up etc...
    Vec3 unknown_0x1a4[3];  // 0x1a4 heading, floor heading and side, see ObjMiddle
    u8 unknown_0x1c8[0x1ec - 0x1c8];
    Vec3 unknown_vec3s[8];  // 0x1ec
};  // 0x24c
size_assert(ObjTargeting, 0x24c);

class ObjExplosion {
public:
    // state is item dependant, see enums in the classes for bomb and kouratogezo
    virtual ~ObjExplosion();  // 807a49b4 vtable 808d1c28
    u16 state;  // 0x2
    u8 padding[2];
    u32 nextState;  // held at -1 if there is no next state
    u32 timer;  // 0xc
    u16 stateCount;  // 0x10
    u8 unknown_0x12[2];
    u16 *ptmfIdxArray;  // 0x14
    void *ptrToStructContainingPtmfArray;  // 0x18 807a4d74 here for example
    Obj *obj;  // 0x1c
};  // 0x20

// Points along the item route spline, route is ObjTargeting::unknown_vec3s
void CalcRoutePoint(const Vec3 *route, Vec3 &dest);  // 807b7f5c
void CalcRoutePointHigh(const Vec3 *route, Vec3 &dest);  // 807b8010

// Gravity constants, in rodata
extern float shellStickGravity;  // 808a6154 2.5
extern float shellRiseGravity;  // 808a6158 4.2
extern float shellFallGravity;  // 808a6168 2.0
extern float freeFallGravity;  // 808a56a8 2.2

}  // namespace Item
#endif