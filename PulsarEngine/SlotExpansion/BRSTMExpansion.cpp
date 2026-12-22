#include <kamek.hpp>
#include <MarioKartWii/Audio/AudioManager.hpp>
#include <MarioKartWii/Audio/RaceMgr.hpp>
#include <MarioKartWii/Race/RaceInfo/RaceInfo.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <core/nw4r/snd/SoundThread.hpp>
#include <core/nw4r/snd/Voice.hpp>
#include <core/rvl/OS/OS.hpp>
#include <Sound/MiscSound.hpp>
#include <IO/Patches.hpp>
#include <SlotExpansion/CupsConfig.hpp>
#include <SlotExpansion/UI/ExpansionUIMisc.hpp>
#include <RetroRewind.hpp>

namespace Pulsar {
namespace Sound {

static char pulPath[0x100];
static const char *itemMusicPath;
static u32 itemMusicLength;

u16 GetCheckpointMusicIndex();
bool IsCheckpointFinalLap();

static snd::SoundArchive::SoundType GetItemMusicType(const snd::SoundArchive &archive, u32 soundId) {
    return itemMusicPath != nullptr ? snd::SoundArchive::SOUND_TYPE_STRM : archive.GetSoundType(soundId);
}
kmCall(0x800a1a3c, GetItemMusicType);
kmCall(0x800a1fa8, GetItemMusicType);

static bool ReadItemMusicStreamInfo(const snd::SoundArchive &archive, u32 soundId, snd::SoundArchive::StrmSoundInfo &info) {
    return archive.detail_ReadStrmSoundInfo(itemMusicPath != nullptr ? SOUND_ID_MC : soundId, &info);
}
kmCall(0x800a2078, ReadItemMusicStreamInfo);

static nw4r::ut::FileStream *OpenItemMusicStream(const snd::SoundArchive &archive, u32 fileId, void *buffer, int size) {
    if (itemMusicPath != nullptr)
        return archive.OpenExtStream(buffer, size, itemMusicPath, 0, itemMusicLength);
    return archive.detail_OpenFileStream(fileId, buffer, size);
}
kmCall(0x800a26c8, OpenItemMusicStream);

static bool ReserveItemMusicStreams(const snd::SoundArchive &archive, snd::SoundArchive::SoundArchivePlayerInfo &info) {
    const bool read = archive.ReadSoundArchivePlayerInfo(&info);
    const Audio::Manager *manager = Audio::Manager::sInstance;
    if (read && manager != nullptr && &archive == &manager->EGG::ArcPlayer::dvdSoundArchive && info.strmSoundCount < 4)
        info.strmSoundCount = 4;
    return read;
}
kmCall(0x800a0c0c, ReserveItemMusicStreams);
kmCall(0x800a0dc8, ReserveItemMusicStreams);

static bool AllocItemMusicVoices(snd::detail::StrmPlayer &player, int voiceOutCount) {
    const bool allocated = player.AllocVoices(voiceOutCount);
    // Stream refill follows the first voice output, so all outputs must stay in sync.
    if (allocated && voiceOutCount == 1 && (player.id == SOUND_ID_STAR || player.id == SOUND_ID_MEGA)) {
        const int level = OS::DisableInterrupts();
        for (u32 i = 0; i < player.trackCount; ++i) {
            snd::detail::Voice *voice = player.tracks[i].voice;
            if (voice != nullptr)
                voice->voiceOutParamPitchDisableFlag = false;
        }
        OS::RestoreInterrupts(level);
    }
    return allocated;
}
kmCall(0x800a5f08, AllocItemMusicVoices);

static snd::SoundStartable::StartResult HoldItemMusic(snd::SoundStartable &startable, snd::SoundHandle &handle, u32 soundId) {
    if (soundId != SOUND_ID_STAR && soundId != SOUND_ID_MEGA)
        return startable.detail_HoldSound(&handle, soundId, nullptr);

    snd::SoundArchivePlayer &player = *Audio::Manager::sInstance->soundArchivePlayer;
    OS::Mutex &mutex = snd::detail::SoundThread::GetInstance().mutex;
    OS::LockMutex(&mutex);

    u32 length = 0;
    const char *path = soundId == SOUND_ID_STAR ? starMusicFile : megaMusicFile;
    if (handle.basicSound == nullptr || handle.basicSound->soundId != soundId) {
        const s32 entry = IOOverrides::ConvertPathToEntryNumWithLooseOverride(path);
        DVD::FileInfo file;
        if (entry >= 0 && DVD::FastOpen(entry, &file)) {
            length = file.length;
            DVD::Close(&file);
        }
    }

    snd::SoundStartable::StartResult result = snd::SoundStartable::START_ERR_NOT_ENOUGH_INSTANCE;
    snd::SoundArchive::StrmSoundInfo streamInfo;
    if (length != 0 && player.soundArchive->detail_ReadStrmSoundInfo(SOUND_ID_MC, &streamInfo)) {
        if (handle.basicSound != nullptr)
            handle.basicSound->Stop(0);

        const snd::detail::StrmBufferPool &buffers = player.strmBufferPool;
        // Leave both original stream slots available for race music transitions.
        typedef nw4r::ut::LinkList<snd::detail::StrmSound, offsetof(snd::detail::StrmSound, priorityLink)> StreamList;
        StreamList &streams = player.strmSoundInstanceManager.priorityList;
        u32 itemCount = 0;
        for (StreamList::Iterator it = streams.GetBeginIter(); it != streams.GetEndIter(); ++it) {
            if (it->soundId == SOUND_ID_STAR || it->soundId == SOUND_ID_MEGA)
                ++itemCount;
        }
        if (itemCount < 2 && !player.strmSoundInstanceManager.pool.IsEmpty() && buffers.blockCount - buffers.allocCount >= streamInfo.allocChannelCount) {
            // Keep the item's archive priority so ordinary kart sounds cannot interrupt it.
            itemMusicPath = path;
            itemMusicLength = length;
            result = startable.detail_HoldSound(&handle, soundId, nullptr);
            itemMusicPath = nullptr;
        }
    } else {
        // A stock sound with the same ID would stay held even after stream resources free up.
        result = startable.detail_HoldSound(&handle, soundId, nullptr);
    }
    OS::UnlockMutex(&mutex);
    return result;
}
kmCall(0x807082ac, HoldItemMusic);
kmCall(0x807177b8, HoldItemMusic);

static void PauseItemMusic(snd::detail::BasicSound &sound, bool pause, int fadeFrames) {
    if (!pause && sound.autoStopFlag && sound.autoStopCounter == 0 && (sound.soundId == SOUND_ID_STAR || sound.soundId == SOUND_ID_MEGA)
      && (sound.pauseState == snd::detail::BasicSound::PAUSE_STATE_PAUSED || sound.pauseState == snd::detail::BasicSound::PAUSE_STATE_PAUSING))
        sound.autoStopCounter = 1;
    sound.Pause(pause, fadeFrames);
}
kmCall(0x800a35a0, PauseItemMusic);

static bool ResolveKCMenuMusicPath(const SectionId section, const char *&extFilePath) {
    if (section >= SECTION_MAIN_MENU_FROM_BOOT && section <= SECTION_MAIN_MENU_FROM_LICENSE) {
        extFilePath = titleMusicFile;
        return true;
    }
    if (section >= SECTION_P1_WIFI && section <= SECTION_P2_WIFI_FROOM_COIN_VOTING) {
        if (IsWifiLobbySection(section))
            extFilePath = wifilobbyMusicFile;
        else
            extFilePath = wifiMusicFile;
        return true;
    }
    if ((section >= SECTION_SINGLE_P_FROM_MENU && section <= SECTION_SINGLE_P_LIST_RACE_GHOST) || section == SECTION_LOCAL_MULTIPLAYER) {
        extFilePath = offlineMusicFile;
        return true;
    }

    return false;
}

static bool CheckBRSTMPath(const char *path) {
    return IOOverrides::ConvertPathToEntryNumWithLooseOverride(path) >= 0;
}

s32 CheckBRSTMRoot(const char *root, PulsarId id, const char *lapSpecifier, const char *musicSpecifier = "") {
    const CupsConfig *cupsConfig = CupsConfig::sInstance;
    const u8 variantIdx = cupsConfig->GetCurVariantIdx();
    const char *creatorName = cupsConfig->GetFileName(id, variantIdx);
    if (creatorName != nullptr) {
        snprintf(pulPath, 0x100, "%sstrm/%s%s%s.brstm", root, creatorName, lapSpecifier, musicSpecifier);
        if (CheckBRSTMPath(pulPath))
            return 0;
    }
    if (variantIdx != 0) {
        creatorName = cupsConfig->GetFileName(id, 0);
        if (creatorName != nullptr) {
            snprintf(pulPath, 0x100, "%sstrm/%s%s%s.brstm", root, creatorName, lapSpecifier, musicSpecifier);
            if (CheckBRSTMPath(pulPath))
                return 0;
        }
    }
    char trackName[0x100];
    UI::GetTrackBMG(trackName, id);
    snprintf(pulPath, 0x100, "%sstrm/%s%s%s.brstm", root, trackName, lapSpecifier, musicSpecifier);
    if (CheckBRSTMPath(pulPath))
        return 0;

    snprintf(pulPath, 0x50, "%sstrm/%d%s%s.brstm", root, CupsConfig::ConvertTrack_PulsarIdToRealId(id), lapSpecifier, musicSpecifier);
    if (CheckBRSTMPath(pulPath))
        return 0;
    return -1;
}

static bool ResolveTrackFanfareGP1Path(const nw4r::snd::DVDSoundArchive *archive, SoundIDs soundId, const char *&extFilePath) {
    // The stream hook also runs during awards; reject non-winning sounds before accessing race state.
    if (soundId != SOUND_ID_1STPLACE_FINISH_RESULTS && soundId != SOUND_ID_1STPLACE_FINISH_FANFARE && soundId != SOUND_ID_VS_1STPLACE_FINISH_RESULTS && soundId != SOUND_ID_MISSION_BOSS_WIN_FANFARE)
        return false;
    const Audio::RaceMgr *raceAudioMgr = Audio::RaceMgr::sInstance;
    const PulsarId track = CupsConfig::sInstance->GetWinning();
    if (raceAudioMgr == nullptr || CupsConfig::IsReg(track) || Raceinfo::sInstance->players[raceAudioMgr->playerIdFirstLocalPlayer]->position != 1)
        return false;

    if (CheckBRSTMRoot(archive->extFileRoot, track, "_o_FanfareGP1_32", "") < 0)
        return false;
    extFilePath = pulPath;
    return true;
}

s32 CheckBRSTM(const nw4r::snd::DVDSoundArchive *archive, PulsarId id, const char *lapSpecifier, const char *musicSpecifier = "") {
    if (CheckBRSTMRoot(archive->extFileRoot, id, lapSpecifier, musicSpecifier) >= 0)
        return 0;
    return CheckBRSTMRoot(archive->extFileRoot, id, lapSpecifier[1] == 'n' ? "_N" : "_F", musicSpecifier);
}

bool HasCheckpointBRSTM(u16 index) {
    const CupsConfig *cupsConfig = CupsConfig::sInstance;
    if (cupsConfig == nullptr)
        return false;

    const PulsarId track = cupsConfig->GetWinning();
    if (CupsConfig::IsReg(track))
        return false;

    char musicSpecifier[4];
    snprintf(musicSpecifier, sizeof(musicSpecifier), "%u", index);

    return CheckBRSTMRoot("/sound/", track, "_n", musicSpecifier) >= 0 || CheckBRSTMRoot("/sound/", track, "_N", musicSpecifier) >= 0;
}

nw4r::ut::FileStream *MusicSlotsExpand(nw4r::snd::DVDSoundArchive *archive, void *buffer, int size, const char *extFilePath, u32 r7, u32 length) {
    const Pulsar::CTMusic isBRSTMOn = static_cast<Pulsar::CTMusic>(Pulsar::Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_CTMUSIC));
    const char firstChar = extFilePath[0xC];
    const CupsConfig *cupsConfig = CupsConfig::sInstance;
    const PulsarId track = cupsConfig->GetWinning();
    register SoundIDs toPlayId;
    asm(mr toPlayId, r20;);

    if (isBRSTMOn == Pulsar::CTMUSIC_ENABLED && ResolveTrackFanfareGP1Path(archive, toPlayId, extFilePath))
        return archive->OpenExtStream(buffer, size, extFilePath, 0, length);

    if (toPlayId == SOUND_ID_KC) {
        const SectionId section = SectionMgr::sInstance->curSection->sectionId;
        if (ResolveKCMenuMusicPath(section, extFilePath)) {
            return archive->OpenExtStream(buffer, size, extFilePath, 0, length);
        }
    }
    if ((firstChar == 'n' || firstChar == 'S' || firstChar == 'r') && isBRSTMOn == Pulsar::CTMUSIC_ENABLED) {
        if (!CupsConfig::IsReg(track)) {
            register u32 strLength;
            asm(mr strLength, r28;);
            const char finalChar = extFilePath[strLength];
            const bool isFinalLap = finalChar == 'f' || finalChar == 'F' || IsCheckpointFinalLap();
            char musicSpecifier[4] = "";
            const u16 musicIndex = GetCheckpointMusicIndex();
            if (musicIndex > 1)
                snprintf(musicSpecifier, sizeof(musicSpecifier), "%u", musicIndex);

            if (isFinalLap && CheckBRSTM(archive, track, "_final") >= 0) {
                extFilePath = pulPath;
            } else if (CheckBRSTM(archive, track, "_n", musicSpecifier) >= 0) {
                extFilePath = pulPath;
                if (isFinalLap) {
                    Audio::Manager::sInstance->soundArchivePlayer->soundPlayerArray->soundList.GetFront().ambientParam.pitch = 1.06f;
                }
            } else if (CheckBRSTM(archive, track, "_n") >= 0) {
                extFilePath = pulPath;
                if (isFinalLap) {
                    Audio::Manager::sInstance->soundArchivePlayer->soundPlayerArray->soundList.GetFront().ambientParam.pitch = 1.06f;
                }
            }
        }
    }
    return archive->OpenExtStream(buffer, size, extFilePath, 0, length);
}
kmCall(0x8009e0e4, MusicSlotsExpand);

}  // namespace Sound
}  // namespace Pulsar
