#include <kamek.hpp>
#include <core/nw4r/g3d/res/ResFile.hpp>
#include <MarioKartWii/3D/Model/ModelDirector.hpp>
#include <MarioKartWii/Scene/GameScene.hpp>
#include <core/RK/RKSystem.hpp>
#include <core/rvl/gx/GX.hpp>

namespace Pulsar {

// allocate the 64 kib vf work buffer from root mem2 to leave room for the gx fifo in the system heap
kmWrite32(0x800091cc, 0x807f001c);  // lwz r3, 0x1c(r31)

// Only implicit heap allocations reach this call. Both race heaps reset together.
static void *AllocateRaceObject(EGG::Heap &heap, u32 size, s32 alignment) {
    void *(EGG::Heap::*allocate)(u32, s32) = &EGG::Heap::alloc;
    void *block = (heap.*allocate)(size, alignment);
    if (block != nullptr)
        return block;

    const EGG::SceneManager *manager = RKSystem::mInstance.sceneManager;
    if (manager == nullptr || manager->currentScene == nullptr || manager->currentScene->id != SCENE_ID_RACE)
        return nullptr;
    const GameScene *scene = static_cast<const GameScene *>(manager->currentScene);
    EGG::ExpHeap *mem2 = scene->structsHeaps.heaps[1];
    if (&heap != scene->structsHeaps.heaps[0] || mem2 == nullptr || (mem2->dameFlag & 1))
        return nullptr;
    return mem2->alloc(size, alignment);
}
kmCall(0x802299f8, AllocateRaceObject);

static bool SafeCheckRevision(nw4r::g3d::ResFile *file) {
    if (file == nullptr || file->data == nullptr) {
        return false;
    }
    return file->CheckRevision();
}
kmCall(0x8055b810, SafeCheckRevision);

static void SafeInit(nw4r::g3d::ResFile *file) {
    if (file == nullptr || file->data == nullptr) {
        return;
    }
    file->Init();
}
kmCall(0x8055b81c, SafeInit);

static bool SafeBind(nw4r::g3d::ResFile *file, nw4r::g3d::ResFile *rhs) {
    if (file == nullptr || file->data == nullptr || rhs == nullptr || rhs->data == nullptr) {
        return false;
    }
    return file->Bind(*rhs);
}
kmCall(0x8055b838, SafeBind);
kmCall(0x8055b854, SafeBind);

// GameScene::reinit+0x1C, "bl GameScene::Reset", before it frees the structs heaps: the outgoing scene's light textures
// still have EFB copies queued into them, so drain the GPU first, as EGG::SceneManager::destroyScene does.
static void ResetAndDrainGpu(GameScene &scene) {
    scene.Reset();
    GX::Flush();
    GX::DrawDone();
}
kmCall(0x8051b7cc, ResetAndDrainGpu);

static const char *GetLinkedTextureName(const nw4r::g3d::ResTexPlttInfoData *info) {
    register const nw4r::g3d::ResMdl *model;
    asm(mr model, r23;);

    const u32 mdl = reinterpret_cast<u32>(model->data);
    const u32 offset = reinterpret_cast<u32>(info) - mdl;
    const u32 size = model->data->header.size;
    if ((offset & 3) != 0 || offset >= size || size - offset < sizeof(*info))
        return nullptr;

    // Texture names can live in the BRRES string pool outside the MDL0 block.
    const u32 archive = mdl + model->data->offsetToBRRES;
    const u32 bankStart = mdl & 0xf0000000;
    const u32 bankEnd = bankStart == 0x80000000 ? 0x81800000 : 0x94000000;
    if ((archive & 3) != 0 || archive < bankStart || archive > mdl - sizeof(nw4r::g3d::ResFileHeaderData))
        return nullptr;

    const u32 end = archive + reinterpret_cast<const nw4r::g3d::ResFileHeaderData *>(archive)->fileSize;
    if (end <= mdl || end > bankEnd || size > end - mdl)
        return nullptr;

    if (info->offsetToTexName == 0)
        return nullptr;
    const u32 name = reinterpret_cast<u32>(info) + info->offsetToTexName;
    if (name < archive || name >= end)
        return nullptr;

    for (u32 i = name; i < end; ++i) {
        if (*reinterpret_cast<const char *>(i) == '\0')
            return reinterpret_cast<const char *>(name);
    }
    return nullptr;
}
kmCall(0x80228a44, GetLinkedTextureName);

// Skip invalid links and keep the resolved name in r22 for the original comparison.
kmWrite32(0x80228a48, 0x2c030000);
kmWrite32(0x80228a4c, 0x4182008c);
kmWrite32(0x80228a50, 0x7c761b78);

static u16 missingEmitterFlags = 0;

static asmFunc SafeReadEmitterFlags() {
    ASM(
        nofralloc;
        cmpwi r3, 0;
        bne + found;
        lis r3, missingEmitterFlags @ha;
        addi r3, r3, missingEmitterFlags @l;
        subi r3, r3, 0x96;
    found:
        lbz r0, 0x96(r3);
        blr;
    )
}
kmCall(0x802245e8, SafeReadEmitterFlags);

}  // namespace Pulsar