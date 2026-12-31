#include <Network/Tag/Tag.hpp>
#include <UI/VRLeaderboard/VRLeaderboard.hpp>
#include <Network/Ranking.hpp>
#include <Network/FroomCPUs.hpp>
#include <SlotExpansion/CupsConfig.hpp>
#include <Race/CustomCharacters.hpp>
#include <Race/200ccParams.hpp>
#include <PulsarSystem.hpp>
#include <Settings/Settings.hpp>
#include <Ghost/PULLeaderboard.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <core/nw4r/ut/Misc.hpp>
#include <UI/UI.hpp>
#include <MarioKartWii/UI/Page/Other/Globe.hpp>
#include <MarioKartWii/UI/Page/Other/GlobeSearch.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/RKNet/USER.hpp>
#include <core/nw4r/lyt/TextBox.hpp>

namespace Pulsar {
namespace Tag {

u32 count;
Definition *tags;
static u32 currentPid;
static u32 selected;
Definition *placementTag;
static UnlockQueue queues[4];
static bool unlocked[RRUnlock::capacity];
static bool *times;
static PendingRace pending;

void Load(const ConfigFile &config, u32 size, u32 firstTrack) {
    const u32 start = (config.header.offsets[SECTION_CUPS] + config.GetSection<CupsHolder>().header.size + 3) & ~3u;
    const u32 end = config.header.offsets[SECTION_BMG];
    if (start >= end || end > size || end - start < 8)
        return;
    const Section &section = *reinterpret_cast<const Section *>(reinterpret_cast<const u8 *>(&config) + start);
    if (section.magic != 'TAG1' || section.count > RRUnlock::capacity || end - start != 8 + section.count * sizeof(Definition))
        return;
    if (tags == nullptr)
        tags = new Definition[RRUnlock::capacity];
    for (u32 i = 0; i < section.count; ++i) {
        const Definition &tag = section.tags[i];
        if (!tag.id || !tag.threshold || !tag.text[0] || tag.rule > ROYALE_RACES || (tag.rule == VR_PLACEMENT && tag.threshold > maxVRRank) || (tag.UsesVehicle() && tag.character > PHANTOM)
          || ((tag.rule <= RANKING_BADGE || tag.rule == FAVORITE_CHARACTER || tag.rule == CHARACTER_EVENTS) && tag.character > Driver::CHARACTER_COUNT)
          || (tag.UsesTrack() && tag.TrackIndex() >= config.GetSection<CupsHolder>().ctsCupCount * 4) || (tag.rule == STAFF_GHOST && (tag.mode > 4 || tag.threshold != 1))
          || (tag.UsesFriendCode() && tag.character > 127) || (tag.rule == RANKING_BADGE && (tag.threshold < Ranking::SPECIAL_BADGE_FIRST || tag.threshold > Ranking::SPECIAL_BADGE_LAST))
          || (tag.rule == SLOT_RACES && (tag.character == Driver::CHARACTER_COUNT || !tag.slot || tag.slot > Driver::MAX_CUSTOM_CHARACTER_SLOTS)))
            Debug::FatalError(ConfigFile::error);
        for (u32 c = 0; c < 32 && tag.text[c]; ++c)
            if (tag.text[c] < 32)
                Debug::FatalError(ConfigFile::error);
        u32 j = 0;
        while (j < count && tags[j].id != tag.id) ++j;
        if (j == count) {
            if (count == RRUnlock::capacity)
                Debug::FatalError("Too many online tags. Use up to 511 unique tags across RT, CT and BT.");
            Definition &loaded = tags[count++];
            loaded = tag;
            if (tag.rule == VR_PLACEMENT) {
                loaded.placement = 0;
                placementTag = &loaded;
            } else if (tag.rule == CHARACTER_RACES) {
                loaded.rule = CHARACTER_EVENTS;
            } else if (tag.rule == VEHICLE_RACES) {
                loaded.rule = VEHICLE_EVENTS;
            } else if (tag.rule == ALL_TIMES || tag.rule == ALL_GHOSTS) {
                loaded.mode = firstTrack != 0;
            } else if (tag.UsesTrack()) {
                const u32 index = firstTrack + tag.TrackIndex();
                loaded.character = index >> 8;
                loaded.slot = index;
            }
        }
    }
}

static bool HasRequiredBadge(const Definition &tag) {
    return tag.rule != RANKING_BADGE || Ranking::IsSpecialBadgeAvailable(tag.threshold);
}

void LoadTimes() {
    const CupsConfig &cups = *CupsConfig::sInstance;
    const u32 tracks = cups.GetRetroTrackCount() + cups.GetCTOnlyTrackCount();
    for (u32 i = 0; i < count; ++i) {
        const Definition &tag = tags[i];
        if (tag.rule != TRACK_TIME && tag.rule != ALL_TIMES)
            continue;
        if (!times) {
            times = new bool[tracks];
            memset(times, 0, tracks);
        }
        const u32 first = tag.rule == TRACK_TIME ? tag.TrackIndex() : tag.mode ? cups.GetRetroTrackCount() : 0;
        const u32 end = tag.rule == TRACK_TIME ? first + 1 : tag.mode ? tracks : cups.GetRetroTrackCount();
        for (u32 j = first; j < end && j < tracks; ++j) {
            if (times[j])
                continue;
            const PulsarId id = static_cast<PulsarId>(PULSARID_FIRSTCT + j);
            for (u32 v = 0; v <= cups.GetTrack(id).variantCount; ++v) {
                if (Ghosts::Leaderboard::HasTime(id, v)) {
                    times[j] = true;
                    break;
                }
            }
        }
    }
}

void RecordTime(u32 track) {
    const u32 index = track - PULSARID_FIRSTCT;
    const CupsConfig &cups = *CupsConfig::sInstance;
    if (times && index < cups.GetRetroTrackCount() + cups.GetCTOnlyTrackCount() && !times[index]) {
        times[index] = true;
        Refresh();
    }
}

static bool HasGhostWin(u32 index, u8 selectedMode) {
    const Track &track = CupsConfig::sInstance->GetTrack(static_cast<PulsarId>(PULSARID_FIRSTCT + index));
    for (u32 mode = 0; track.crc32 && mode < 4; ++mode) {
        if (selectedMode && selectedMode != mode + 1)
            continue;
        for (u32 v = 0; v <= track.variantCount; ++v)
            if (Settings::Mgr::Get().HasTrophy(track.crc32, static_cast<u8>(v), static_cast<TTMode>(mode)))
                return true;
    }
    return false;
}

static bool MatchesPlayerResult(const RaceinfoPlayer &local, u64 friendCode, bool beat) {
    const RKNet::Controller *net = RKNet::Controller::sInstance;
    const RKNet::USERHandler *users = RKNet::USERHandler::sInstance;
    if (!net || !users)
        return false;
    const RacedataScenario &race = Racedata::sInstance->racesScenario;
    u32 remaining = net->subs[net->currentSub].availableAids;
    for (u32 i = 0; i < race.playerCount; ++i) {
        const u8 aid = net->aidsBelongingToPlayerIds[i];
        if (aid >= 12 || !(remaining & (1u << aid)))
            continue;
        // Only the first player on a console owns its friend code.
        remaining &= ~(1u << aid);
        if (race.players[i].playerType != PLAYER_REAL_ONLINE || FroomCPUs::IsCPU(i) || users->receivedPackets[aid].fc != friendCode)
            continue;
        const RaceinfoPlayer &other = *Raceinfo::sInstance->players[i];
        if ((other.stateFlags & 0x10) || !other.position || !other.raceFinishTime->isActive)
            return false;
        const RaceinfoPlayer &first = beat ? local : other;
        const RaceinfoPlayer &second = beat ? other : local;
        return first.position < second.position && *first.raceFinishTime < *second.raceFinishTime;
    }
    return false;
}

static void Evaluate(
  RRUnlock::Profile &profile, u32 vr, u32 br, bool changed, const RRUnlock::RaceCount *progress = nullptr, const bool *online = nullptr, u32 raceCount = 0, bool recordModes = false) {
    u32 modeRaces[modeCount] = {};
    if (recordModes) {
        for (u32 i = 0; i < modeCount; ++i) {
            if (!pending.modes[i])
                continue;
            const RRUnlock::RaceCount *record = RRUnlock::RecordRace(profile.pid, 0, RRUnlock::firstModeId + i, false);
            if (record)
                modeRaces[i] = record->races;
        }
    }
    const RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    const RKSYS::LicenseMgr &license = save.licenses[save.curLicenseId];
    const CupsConfig &cups = *CupsConfig::sInstance;
    UnlockQueue &queue = queues[RKSYS::Mgr::sInstance->curLicenseId];
    if (queue.pid != profile.pid) {
        queue.pid = profile.pid;
        queue.size = queue.saved = 0;
    }
    if (profile.miiOutfitC == RRUnlock::MII_C_LOCKED && vr >= miiOutfitCVR) {
        profile.miiOutfitC = RRUnlock::MII_C_PENDING;
        changed = true;
    }
    queue.miiOutfitCPending = profile.miiOutfitC == RRUnlock::MII_C_PENDING;
    u32 trophies = 0;
    u32 ctTrophies = 0;
    if (Settings::Mgr::IsCreated()) {
        ctTrophies = Settings::Mgr::Get().GetCTTrophyCount();
        for (u32 mode = 0; mode < 4; ++mode) trophies += Settings::Mgr::Get().GetTrophyCount(static_cast<TTMode>(mode));
    }
    if (placementTag)
        placementTag->placement = profile.bestVRRank;
    u32 equipped = 0;
    for (u32 i = 0; i < count; ++i) {
        const Definition &tag = tags[i];
        if (!HasRequiredBadge(tag)) {
            unlocked[i] = false;
            continue;
        }
        u32 slot = 0;
        while (slot < RRUnlock::capacity && profile.unlocked[slot] && profile.unlocked[slot] != tag.id) ++slot;
        unlocked[i] = slot < RRUnlock::capacity && profile.unlocked[slot] == tag.id;
        if (!unlocked[i]) {
            u32 value = 0;
            switch (tag.rule) {
                case ONLINE_TRACK_RACES:
                    if (online && progress && progress->id == PULSARID_FIRSTCT + tag.TrackIndex())
                        value = progress->races;
                    break;
                case LICENSE_CODE:
                    if (tag.FriendCode() == DWC::CreateFriendKey(&license.dwcAccUserData))
                        value = tag.threshold;
                    break;
                case BEAT_PLAYER:
                case LOSE_TO_PLAYER:
                    if (online && online[i])
                        value = tag.threshold;
                    break;
                case ONLINE_RACES:
                case OFFLINE_RACES:
                    if ((tag.rule == ONLINE_RACES) == (online != nullptr))
                        value = raceCount;
                    break;
                case STAFF_GHOST:
                    value = Settings::Mgr::IsCreated() && HasGhostWin(tag.TrackIndex(), tag.mode);
                    break;
                case TRACK_TIME:
                    value = times && tag.TrackIndex() < cups.GetRetroTrackCount() + cups.GetCTOnlyTrackCount() && times[tag.TrackIndex()];
                    break;
                case ALL_TIMES:
                case ALL_GHOSTS: {
                    if (!Settings::Mgr::IsCreated())
                        break;
                    const u32 start = tag.mode ? cups.GetRetroTrackCount() : 0;
                    const u32 total = tag.mode ? cups.GetCTOnlyTrackCount() : cups.GetRetroTrackCount();
                    value = total != 0;
                    for (u32 j = start; value && j < start + total; ++j) value = tag.rule == ALL_TIMES ? times && times[j] : HasGhostWin(j, 0);
                    break;
                }
                case GP_GOLDS:
                case GP_STARS:
                    if (Settings::Mgr::IsCreated()) {
                        const u32 cupCount = (cups.GetRetroTrackCount() + cups.GetCTOnlyTrackCount()) / 4;
                        for (u32 cup = 0; cup < cupCount; ++cup) {
                            for (u32 cc = 0; cc < 4; ++cc) {
                                const u8 status = Settings::Mgr::GetGPStatus(cup, cc);
                                if (status != 0xff && (tag.rule == GP_GOLDS ? Settings::Mgr::ComputeTrophyFromStatus(status) == 0 : Settings::Mgr::ComputeRankFromStatus(status) <= GPRANK_1STAR))
                                    ++value;
                            }
                        }
                    }
                    break;
                case FAVORITE_CHARACTER:
                    value = license.racesOnCharacter[tag.character] && license.GetFavouriteCharacter() == tag.character;
                    break;
                case FAVORITE_VEHICLE:
                    value = license.racesOnKart[tag.character] && license.GetFavouriteKart() == tag.character;
                    break;
                case HITS_DELIVERED:
                    value = license.itemHitsDelivered;
                    break;
                case HITS_RECEIVED:
                    value = license.itemHitsReceived;
                    break;
                case CHARACTER_EVENTS:
                    value = license.racesOnCharacter[tag.character];
                    break;
                case VEHICLE_EVENTS:
                    value = license.racesOnKart[tag.character];
                    break;
                case BATTLES:
                    value = license.totalBattlePlayed;
                    break;
                case TRICKS:
                    value = license.tricksPerformed;
                    break;
                case DISTANCE_KM:
                    value = static_cast<u32>(license.GetDistanceTravelled());
                    break;
                case FIRST_DISTANCE_KM:
                    value = static_cast<u32>(license.GetDistancetravelledwhilein1stplace());
                    break;
                case WHEEL_EVENTS:
                    value = license.racesOnWheel + license.battlesOnWheel;
                    break;
                case RACE_OPPONENTS_BEATEN:
                    value = license.GetWFCVSWins();
                    break;
                case RACE_OPPONENTS_LOST:
                    value = license.GetWFCVSLosses();
                    break;
                case BATTLE_OPPONENTS_BEATEN:
                    value = license.GetWFCBattleWins();
                    break;
                case BATTLE_OPPONENTS_LOST:
                    value = license.GetWFCBattleLosses();
                    break;
                case VEHICLE_WINS:
                    if (!online && progress && progress->id == tag.character)
                        value = progress->wins;
                    break;
                case TROPHIES:
                    value = trophies;
                    break;
                case RANKING_BADGE:
                    value = tag.threshold;
                    break;
                case CT_TROPHIES:
                    value = ctTrophies;
                    break;
                case VR:
                    value = vr;
                    break;
                case CUSTOM_RACES:
                    value = profile.customRaces;
                    break;
                case SLOT_RACES:
                    value = profile.slotRaces[tag.character][tag.slot - 1];
                    break;
                case CHARACTER_WINS:
                    value = profile.characterWins[tag.character];
                    break;
                case TOTAL_RACES:
                    value = profile.races;
                    break;
                case TOTAL_WINS:
                    value = profile.wins;
                    break;
                case PODIUMS:
                    value = profile.podiums;
                    break;
                case ITEM_RAIN_RACES:
                case OTT_RACES:
                case CC200_RACES:
                case CT_RACES:
                case ROYALE_RACES:
                    value = modeRaces[tag.rule - ITEM_RAIN_RACES];
                    break;
                case VR_PLACEMENT:
                    if (tag.placement && tag.placement <= tag.threshold)
                        value = tag.threshold;
                    break;
                case BR:
                    value = br;
                    break;
            }
            if (value < tag.threshold)
                continue;
            if (slot == RRUnlock::capacity) {
                // Reuse a retired ID only when the unlock history is full.
                for (slot = 0; slot < RRUnlock::capacity; ++slot) {
                    u32 j = 0;
                    while (j < count && profile.unlocked[slot] != tags[j].id) ++j;
                    if (j == count)
                        break;
                }
            }
            if (slot < RRUnlock::capacity) {
                profile.unlocked[slot] = tag.id;
                unlocked[i] = true;
                queue.indices[queue.size++] = i;
                changed = true;
            }
        }
        if (unlocked[i] && profile.selected == tag.id)
            equipped = tag.id;
    }
    selected = equipped;
    currentPid = profile.pid;
    if ((changed || queue.saved != queue.size) && RRUnlock::Save())
        queue.saved = queue.size;
}

bool IsMiiOutfitCUnlocked() {
    const RKSYS::Mgr *save = RKSYS::Mgr::sInstance;
    if (save && save->curLicenseId >= 0 && save->curLicenseId < 4 && save->licenses[save->curLicenseId].vr.points >= miiOutfitCVR)
        return true;
    nw4r::ut::AutoMutexLock lock(RRUnlock::mutex);
    const RRUnlock::Profile *profile = RRUnlock::Load(Ranking::GetCurrentLicensePID());
    return profile && profile->miiOutfitC != RRUnlock::MII_C_LOCKED;
}

bool NextUnlock(const Definition *&tag) {
    const u32 pid = Ranking::GetCurrentLicensePID();
    if (!pid || !OS::TryLockMutex(&RRUnlock::mutex))
        return false;
    UnlockQueue &queue = queues[RKSYS::Mgr::sInstance->curLicenseId];
    tag = nullptr;
    if (queue.pid == pid && !queue.miiOutfitCPending) {
        while (queue.saved) {
            const Definition &next = tags[queue.indices[0]];
            if (HasRequiredBadge(next)) {
                tag = &next;
                break;
            }
            queue.Pop();
        }
    }
    const bool show = queue.pid == pid && (queue.miiOutfitCPending || tag);
    OS::UnlockMutex(&RRUnlock::mutex);
    return show;
}

void AcknowledgeUnlock(const Definition *tag) {
    nw4r::ut::AutoMutexLock lock(RRUnlock::mutex);
    const u32 pid = Ranking::GetCurrentLicensePID();
    if (!pid)
        return;
    UnlockQueue &queue = queues[RKSYS::Mgr::sInstance->curLicenseId];
    if (queue.pid != pid)
        return;
    if (!tag && queue.miiOutfitCPending) {
        RRUnlock::Profile *profile = RRUnlock::Load(pid);
        if (profile) {
            profile->miiOutfitC = RRUnlock::MII_C_ACKNOWLEDGED;
            RRUnlock::Save();
        }
        queue.miiOutfitCPending = false;
    } else if (queue.saved && &tags[queue.indices[0]] == tag) {
        queue.Pop();
    }
}

void CheckRatings(u32 pid, u32 vr, u32 br, u32 rank) {
    if (!pid || pid != Ranking::GetCurrentLicensePID())
        return;
    nw4r::ut::AutoMutexLock lock(RRUnlock::mutex);
    RRUnlock::Profile *profile = RRUnlock::Load(pid);
    if (!profile)
        return;
    const bool improved = placementTag && rank && rank <= placementTag->threshold && (!profile->bestVRRank || rank < profile->bestVRRank);
    if (improved)
        profile->bestVRRank = rank;
    Evaluate(*profile, vr, br, improved);
}

void Refresh(u32 rank) {
    const u32 pid = Ranking::GetCurrentLicensePID();
    if (pid) {
        RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
        const RKSYS::LicenseMgr &license = save.licenses[save.curLicenseId];
        CheckRatings(pid, license.vr.points, license.br.points, rank);
    }
}

static void CaptureRaceModes(bool online) {
    const System &system = *System::sInstance;
    const CupsConfig &cups = *CupsConfig::sInstance;
    const u32 ctIndex = cups.GetWinning() - PULSARID_FIRSTCT - cups.GetRetroTrackCount();
    const u16 customCC = IsOfflineVS() ? System::offlineCustomEngineClass : (IsFriendRoom() ? system.netMgr.hostCustomEngineClass : 0);
    const bool ott = system.IsContext(PULSAR_MODE_OTT);
    pending.modes[0] = !ott && system.IsContext(PULSAR_ITEMMODERAIN);
    pending.modes[OTT_RACES - ITEM_RAIN_RACES] = online && ott;
    pending.modes[CC200_RACES - ITEM_RAIN_RACES] =
      customCC >= 100 ? customCC == 200 : system.IsContext(PULSAR_200_WW) || (Race::Is200cc() && Racedata::sInstance->racesScenario.settings.engineClass != CC_50 && !system.IsContext(PULSAR_500));
    pending.modes[CT_RACES - ITEM_RAIN_RACES] = ctIndex < cups.GetCTOnlyTrackCount();
    pending.modes[ROYALE_RACES - ITEM_RAIN_RACES] = system.IsContext(PULSAR_MODE_BATTLEROYALE);
}

void FinishRace(u8 playerId, bool eliminated) {
    if (!count)
        return;
    const RacedataScenario &race = Racedata::sInstance->racesScenario;
    const GameMode mode = race.settings.gamemode;
    if (mode != MODE_GRAND_PRIX && mode != MODE_VS_RACE && mode != MODE_PRIVATE_VS && mode != MODE_PUBLIC_VS)
        return;
    const RacedataPlayer &player = race.players[playerId];
    const RaceinfoPlayer &info = *Raceinfo::sInstance->players[playerId];
    if (player.playerType != PLAYER_REAL_LOCAL || player.hudSlotId != 0 || race.settings.gametype != GAMETYPE_DEFAULT || (info.stateFlags & 0x10) || !info.raceFinishTime->isActive || !info.position)
        return;
    pending.pid = Ranking::GetCurrentLicensePID();
    if (!pending.pid)
        return;
    pending.offline = mode == MODE_GRAND_PRIX || mode == MODE_VS_RACE;
    if (pending.offline)
        CaptureRaceModes(false);
    if (eliminated)
        return;
    pending.character = player.characterId < Driver::CHARACTER_COUNT ? player.characterId : Driver::CHARACTER_COUNT;
    pending.slot = Race::GetPlayerCustomCharacterSlot(playerId, player.characterId) & ~Driver::SHINY_SLOT_FLAG;
    pending.kart = player.kartId;
    pending.position = info.position;
}

void FinishOnlineRace() {
    const RacedataScenario &race = Racedata::sInstance->racesScenario;
    const GameMode mode = race.settings.gamemode;
    if (!count || (mode != MODE_PRIVATE_VS && mode != MODE_PUBLIC_VS) || race.settings.gametype != GAMETYPE_DEFAULT)
        return;
    for (u32 i = 0; i < race.playerCount; ++i) {
        if (race.players[i].playerType != PLAYER_REAL_LOCAL || race.players[i].hudSlotId != 0 || FroomCPUs::IsCPU(i))
            continue;
        const RaceinfoPlayer &info = *Raceinfo::sInstance->players[i];
        if (!(info.stateFlags & 0x02) || (info.stateFlags & 0x10) || !info.raceFinishTime->isActive || !info.position)
            return;
        pending.pid = Ranking::GetCurrentLicensePID();
        if (!pending.pid)
            return;
        pending.offline = false;
        pending.onlineComplete = true;
        CaptureRaceModes(true);
        const PulsarId track = CupsConfig::sInstance->GetWinning();
        pending.track = PULSARID_NONE;
        for (u32 j = 0; j < count; ++j) {
            const Definition &tag = tags[j];
            if (tag.rule == BEAT_PLAYER || tag.rule == LOSE_TO_PLAYER)
                pending.matched[j] = MatchesPlayerResult(info, tag.FriendCode(), tag.rule == BEAT_PLAYER);
            if (tag.rule == ONLINE_TRACK_RACES && PULSARID_FIRSTCT + tag.TrackIndex() == track) {
                pending.track = track;
                pending.crc32 = CupsConfig::sInstance->GetCRC32(track);
            }
        }
        return;
    }
}

static void SaveRaceProgress() {
    if (!pending.pid)
        return;
    const u32 pid = pending.pid;
    pending.pid = 0;
    const u32 position = pending.position;
    pending.position = 0;
    const bool onlineComplete = pending.onlineComplete;
    pending.onlineComplete = false;
    if (pid != Ranking::GetCurrentLicensePID())
        return;
    nw4r::ut::AutoMutexLock lock(RRUnlock::mutex);
    RRUnlock::Profile *profile = RRUnlock::Load(pid);
    if (!profile)
        return;
    const RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    const RKSYS::LicenseMgr &license = save.licenses[save.curLicenseId];
    if (position) {
        ++profile->races;
        ++profile->characterRaces[pending.character];
        if (pending.slot) {
            ++profile->customRaces;
            ++profile->slotRaces[pending.character][pending.slot - 1];
        }
        if (position <= 3)
            ++profile->podiums;
        if (position == 1) {
            ++profile->wins;
            ++profile->characterWins[pending.character];
        }
        u32 offline = 0;
        if (pending.offline) {
            const RRUnlock::RaceCount *record = RRUnlock::RecordRace(pid, 0, RRUnlock::offlineId, false);
            if (record)
                offline = record->races;
        }
        const RRUnlock::RaceCount *vehicle = nullptr;
        for (u32 i = 0; i < count; ++i) {
            if (tags[i].rule == VEHICLE_WINS && tags[i].character == pending.kart) {
                vehicle = RRUnlock::RecordRace(pid, 0, pending.kart, position == 1);
                break;
            }
        }
        Evaluate(*profile, license.vr.points, license.br.points, true, vehicle, nullptr, offline, pending.offline);
    } else if (pending.offline) {
        Evaluate(*profile, license.vr.points, license.br.points, false, nullptr, nullptr, 0, true);
    }
    if (onlineComplete) {
        UI::VRLeaderboardPage::CheckPlacement();
        const RRUnlock::RaceCount *record = RRUnlock::RecordRace(pid, 0, RRUnlock::onlineId, false);
        const u32 online = record ? record->races : 0;
        const RRUnlock::RaceCount *progress = nullptr;
        if (pending.track != PULSARID_NONE)
            progress = RRUnlock::RecordRace(pid, pending.crc32, pending.track, false);
        Evaluate(*profile, license.vr.points, license.br.points, false, progress, pending.matched, online, true);
    }
}
static SectionLoadHook saveRaceProgress(SaveRaceProgress);

bool IsUnlocked(u32 id) {
    if (!currentPid || currentPid != Ranking::GetCurrentLicensePID())
        return false;
    for (u32 i = 0; i < count; ++i)
        if (tags[i].id == id)
            return unlocked[i] && HasRequiredBadge(tags[i]);
    return false;
}

void Select(u32 id) {
    nw4r::ut::AutoMutexLock lock(RRUnlock::mutex);
    if (id && !IsUnlocked(id))
        return;
    RRUnlock::Profile *profile = RRUnlock::Load(Ranking::GetCurrentLicensePID());
    if (profile && profile->selected != id) {
        profile->selected = selected = id;
        RRUnlock::Save();
    }
}

const Definition *Selected() {
    if (selected && currentPid == Ranking::GetCurrentLicensePID()) {
        for (u32 i = 0; i < count; ++i)
            if (tags[i].id == selected && HasRequiredBadge(tags[i]))
                return &tags[i];
    }
    return nullptr;
}

// The USER packet carries a nine-bit one-based index and seven check bits for mismatched packs.
static u16 GetCode(u32 index) {
    const u32 id = tags[index].id;
    // Reserve one check value for the placement carried in the low nine bits.
    const u16 check = ((id ^ (id >> 8) ^ (id >> 16) ^ (id >> 24)) & 0x7f) << 9;
    return (check == vrRankCode ? 0 : check) | (index + 1);
}

u16 SendTag() {
    const Definition *tag = Selected();
    if (tag && tag->rule == VR_PLACEMENT)
        return tag->placement ? vrRankCode | tag->placement : 0;
    return tag ? GetCode(tag - tags) : 0;
}

const Definition *ReceiveTag(u16 code, Definition &placement) {
    const u32 rank = code & RRUnlock::capacity;
    if ((code & ~RRUnlock::capacity) == vrRankCode && placementTag && rank && rank <= placementTag->threshold) {
        placement = *placementTag;
        placement.placement = rank;
        return &placement;
    }
    const u32 index = rank - 1;
    if (index < count && &tags[index] != placementTag && code == GetCode(index))
        return &tags[index];
    return nullptr;
}

void ClearColor(LayoutUIControl &control, bool globe) {
    lyt::TextBox *pane = static_cast<lyt::TextBox *>(control.layout.GetPaneByName("user_id"));
    if (!pane)
        return;
    pane->color1[0] = pane->color1[1] = ut::Color(255, 255, 255, 255);
    if (globe)
        pane->material->tevColours[1] = ut::Color(0xccffffff);
}

void Show(LayoutUIControl &control, const char *pane, const Definition &tag, const wchar_t *friendCode) {
    Text::PaneHandler *handler = control.layout.GetTextPaneHandlerByName(pane);
    if (!handler)
        return;
    lyt::TextBox *box = handler->pane;
    const bool resultTag = strcmp(pane, "result_tag") == 0;
    const u32 length = friendCode ? 48 : 33;
    if (handler->stringBufferLength < length) {
        box->AllocStringBuffer(length);
        handler->~PaneHandler();
        handler->Init(box);
    }
    wchar_t text[48] = {};
    u32 start = 0;
    if (friendCode) {
        memcpy(text, friendCode, 14 * sizeof(wchar_t));
        text[14] = L'\n';
        start = 15;
    }
    Text::Info info;
    if (tag.rule == VR_PLACEMENT)
        info.intToPass[0] = tag.placement;
    else
        memcpy(text + start, tag.text, sizeof(tag.text));
    info.strings[0] = text;
    const float height = box->fontSizeY;
    const float spacing = box->lineSpace;
    if (friendCode) {
        box->fontSizeY *= 0.5f;
        box->lineSpace = 0.0f;
    }
    control.SetTextBoxMessage(pane, tag.rule == VR_PLACEMENT ? UI::BMG_TAG_VR_PLACEMENT : UI::BMG_TEXT, &info);
    box->fontSizeY = height;
    box->lineSpace = spacing;
    const bool userId = strcmp(pane, "user_id") == 0;
    if (userId && !friendCode)
        UI::ResetMatColor(box, 0);
    if (userId || resultTag || strcmp(pane, "text") == 0 || strcmp(pane, "race_tag") == 0)
        box->color1[0] = box->color1[1] = ut::Color(tag.color >> 16, tag.color >> 8, tag.color, 255);
}

bool SetResultTag(LayoutUIControl &control, const Definition *tag) {
    Text::PaneHandler *resultTag = control.layout.GetTextPaneHandlerByName("result_tag");
    if (!resultTag)
        return false;

    control.SetPaneVisibility("result_tag", tag != nullptr);
    lyt::TextBox *name = control.layout.GetTextPaneHandlerByName("player_name")->pane;
    name->trans.y = tag ? 10.8f : 3.39f;
    name->fontSizeX = tag ? 18.15f : 26.04f;
    name->fontSizeY = tag ? 22.0f : 31.62f;
    if (tag) {
        resultTag->pane->trans.y = -4.1f;
        Show(control, "result_tag", *tag);
    }
    return true;
}

static const Definition *globeTags[12];
static Definition globePlacements[12];

static void SetMatchingMii(MiiGroup &group, u8 index, u8 aid, u8 slot) {
    group.ReplaceMiiByPlayerMii(index, aid, slot);
    globeTags[index] = ReceiveTag(slot ? 0 : RKNet::USERHandler::sInstance->receivedPackets[aid].tagCode, globePlacements[index]);
}
kmCall(0x80609e20, SetMatchingMii);

static void ShowGlobeTag(LayoutUIControl &control, const char *pane, u32 bmg, const Text::Info *info) {
    register Pages::Globe *globe;
    asm(mr globe, r31;);
    Pages::GlobeSearch *search = SectionMgr::sInstance->curSection->Get<Pages::GlobeSearch>();
    if (count && search) {
        const RKNet::Controller &net = *RKNet::Controller::sInstance;
        for (u32 i = 0; i < 12; ++i) {
            const RandomMatchingPlayer &player = search->matchingPlayers[i];
            if (static_cast<const void *>(&player.onMiiShowing) != globe->onMessageSentHandler)
                continue;
            const Definition *tag = nullptr;
            if (i == 0)
                tag = Selected();
            else if (i >= net.subs[net.currentSub].localPlayerCount)
                tag = globeTags[i];
            if (tag) {
                Show(control, pane, *tag);
                return;
            }
            break;
        }
        ClearColor(control, true);
    }
    control.SetTextBoxMessage(pane, bmg, info);
}
kmCall(0x805e49b8, ShowGlobeTag);
kmCall(0x805e49cc, ShowGlobeTag);

}  // namespace Tag
}  // namespace Pulsar
