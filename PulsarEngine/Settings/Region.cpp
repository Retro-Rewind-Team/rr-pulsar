#include <Settings/Region.hpp>
#include <Settings/Settings.hpp>
#include <core/System/SystemManager.hpp>

namespace Pulsar {
namespace Region {

const Country *GetCountry(u32 id) {
    if (id >= 1 && id <= countryCount)
        return &countries[id - 1];
    return nullptr;
}

u32 GetCountryChoiceCount() {
    return sizeof(countryOrder) / sizeof(countryOrder[0]);
}

u8 GetCountryAt(u32 listIndex) {
    return listIndex < GetCountryChoiceCount() ? countryOrder[listIndex] : 0;
}

u32 GetListIndex(u8 country) {
    for (u32 i = 0; i < GetCountryChoiceCount(); ++i)
        if (countryOrder[i] == country)
            return i;
    return 0;
}

u8 GetSelectedCountry() {
    if (!Settings::Mgr::IsCreated())
        return 0;
    const u8 country = Settings::Mgr::Get().GetDisplayCountry();
    return GetListIndex(country) == 0 ? 0 : country;
}

u32 GetSubregionCount(u8 country) {
    const Country *entry = GetCountry(country);
    return entry == nullptr ? 0 : entry->subregionCount;
}

const Subregion *GetSubregionAt(u8 country, u32 index) {
    const Country *entry = GetCountry(country);
    if (entry == nullptr || index >= entry->subregionCount)
        return nullptr;
    return &subregions[subregionOrder[entry->subregionOffset + index]];
}

const Subregion *GetSubregion(u8 country, u8 state) {
    const Country *parent = GetCountry(country);
    if (parent == nullptr)
        return nullptr;
    for (u32 i = 0; i < parent->subregionCount; ++i) {
        const Subregion *entry = &subregions[parent->subregionOffset + i];
        if (entry->state == state)
            return entry;
    }
    return nullptr;
}

u8 GetSelectedSubregion() {
    if (!Settings::Mgr::IsCreated())
        return 0;
    const u8 state = Settings::Mgr::Get().GetDisplaySubregion();
    return GetSubregion(GetSelectedCountry(), state) == nullptr ? 0 : state;
}

u8 GetWiiCountry() {
    const SystemManager *system = SystemManager::sInstance;
    if (system == nullptr)
        return 0;
    const u8 country = system->simpleAddr.id >> 24;
    return GetCountry(country) == nullptr ? 0 : country;
}

u8 GetEffectiveCountry() {
    const u8 selected = GetSelectedCountry();
    return selected != 0 ? selected : GetWiiCountry();
}

u8 GetLineRegion(u8 country) {
    const Country *entry = GetCountry(country);
    return entry == nullptr ? 7 : entry->lineRegion;
}

bool GetLocation(u32 &location, u16 &longitude, u16 &latitude) {
    const Country *entry = GetCountry(GetSelectedCountry());
    if (entry == nullptr)
        return false;
    const Subregion *subregion = GetSubregion(GetSelectedCountry(), GetSelectedSubregion());
    location = (static_cast<u32>(GetSelectedCountry()) << 24) | (static_cast<u32>(subregion == nullptr ? entry->state : subregion->state) << 16);
    longitude = subregion == nullptr ? entry->longitude : subregion->longitude;
    latitude = subregion == nullptr ? entry->latitude : subregion->latitude;
    return true;
}

void GetPreview(u8 country, u8 state, u16 &longitude, u16 &latitude) {
    const Country *entry = GetCountry(country);
    const Subregion *subregion = GetSubregion(country, state);
    if (entry != nullptr) {
        longitude = subregion == nullptr ? entry->longitude : subregion->longitude;
        latitude = subregion == nullptr ? entry->latitude : subregion->latitude;
    } else {
        longitude = 0;
        latitude = 0;
        if (SystemManager::sInstance != nullptr) {
            SystemManager::sInstance->GetLongitude(longitude, true);
            SystemManager::sInstance->GetLatitude(latitude, true);
        }
    }
}

static bool ReadCountry(const SystemManager &system, u32 &dest, bool showFlag) {
    u32 location;
    u16 longitude, latitude;
    if (!GetLocation(location, longitude, latitude))
        return system.GetCountry(dest, showFlag);
    dest = location;
    return true;
}
kmBranch(0x8054a9dc, ReadCountry);

static bool ReadLongitude(const SystemManager &system, u16 &dest, bool showFlag) {
    u32 location;
    u16 longitude, latitude;
    if (!GetLocation(location, longitude, latitude))
        return system.GetLongitude(dest, showFlag);
    dest = longitude;
    return true;
}
kmBranch(0x8054aa2c, ReadLongitude);

static bool ReadLatitude(const SystemManager &system, u16 &dest, bool showFlag) {
    u32 location;
    u16 longitude, latitude;
    if (!GetLocation(location, longitude, latitude))
        return system.GetLatitude(dest, showFlag);
    dest = latitude;
    return true;
}
kmBranch(0x8054aa04, ReadLatitude);

static u32 GetLocalLineRegion() {
    const u8 country = GetEffectiveCountry();
    return country == 0 ? SystemManager::sInstance->regionId : GetLineRegion(country);
}
kmCall(0x80663170, GetLocalLineRegion);
kmCall(0x806513c8, GetLocalLineRegion);

// Use the selected region line for the USER packet and the local racer's name balloon
kmWrite32(0x80663174, 0x987f00c5);
kmWrite32(0x806513cc, 0x7c641b78);

}  // namespace Region
}  // namespace Pulsar
