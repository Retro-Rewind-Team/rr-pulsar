#include <Network/Rating/ServersideRating.hpp>
#include <Network/Worldwide.hpp>
#include <IO/RRRating.hpp>
#include <MarioKartWii/RKSYS/RKSYSMgr.hpp>
#include <MarioKartWii/Race/RaceData.hpp>
#include <MarioKartWii/UI/Page/Leaderboard/Leaderboard.hpp>
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <MarioKartWii/UI/Section/RKSYSRequester.hpp>
#include <Network/Comp/CompMode.hpp>
#include <Network/GPReport.hpp>
#include <Network/Json.hpp>
#include <Network/NHTTPHelper.hpp>
#include <Network/WiiLink.hpp>
#include <core/nw4r/ut/Misc.hpp>
#include <core/rvl/DWC/NHTTP.hpp>
#include <core/rvl/NHTTP/NHTTP.hpp>
#include <core/rvl/OS/OS.hpp>
#include <core/rvl/VI/VI.hpp>
#include <include/c_stdio.h>

namespace Pulsar {
namespace Network {

RatedMatch ratedMatch = {4, false, 0, 0};

void ReportRating(u32 vr, u32 br) {
    char report[sizeof("vr=4294967295|br=4294967295")];
    snprintf(report, sizeof(report), "vr=%u|br=%u", vr, br);
    Report("wl:mkw_vrbr", report);
}

static void StoreLicenseRating(const RKSYS::Mgr &save, const RKSYS::LicenseMgr &license, u32 attempts) {
    const s32 pid = license.dwcAccUserData.gsProfileId;
    if (pid <= 0)
        return;
    for (u32 i = 0; i < attempts; ++i) {
        if (RRRating::StoreRating(*save.rawRKSYS, pid, license.vr.points, license.br.points))
            return;
    }
    OS::Report("[Pulsar] Failed to save license rating\n");
}

static void SaveRaceStartRating(RKSYSRequester &requester) {
    RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    if (ratedMatch.licenseId >= 4 && save.curLicenseId < 4 && !Comp::IsCompModeActive()) {
        RKSYS::LicenseMgr &license = save.licenses[save.curLicenseId];
        ratedMatch.licenseId = save.curLicenseId;
        ratedMatch.startingVR = license.vr.points;
        ratedMatch.startingBR = license.br.points;

        ratedMatch.useBR = WW::UsesBR(Racedata::sInstance->racesScenario.settings.gamemode == MODE_PUBLIC_BATTLE);
        if (ratedMatch.useBR) {
            license.br.AddPoints(-1);
            StoreLicenseRating(save, license, 1);
        }
    }
    requester.RequestSaveLicense();
}
kmCall(0x80856640, SaveRaceStartRating);

void FinishRatedMatch() {
    if (ratedMatch.licenseId >= 4)
        return;

    const RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    const RKSYS::LicenseMgr &license = save.licenses[ratedMatch.licenseId];
    StoreLicenseRating(save, license, 2);
    ratedMatch.licenseId = 4;
    if (license.vr.points != ratedMatch.startingVR || license.br.points != ratedMatch.startingBR)
        ReportRating(license.vr.points, license.br.points);
}

static void SaveRatingOnSectionExit(RKSYSRequester &requester) {
    const SectionMgr &sections = *SectionMgr::sInstance;
    const SectionId current = sections.curSection->sectionId;
    const SectionId next = sections.nextSectionId;
    const bool racing = current == SECTION_P1_WIFI_VS || current == SECTION_P2_WIFI_VS || current == SECTION_P1_WIFI_BT || current == SECTION_P2_WIFI_BT;
    if (ratedMatch.licenseId < 4 && !ratedMatch.useBR && racing && (next == SECTION_WIFI_DISCONNECT_ERROR || next == SECTION_WIFI_DISCONNECT_GENERAL)) {
        RKSYS::Mgr::sInstance->licenses[ratedMatch.licenseId].vr.AddPoints(-1);
        requester.RequestSaveLicense();
    }
    FinishRatedMatch();
    requester.HandleAllRequests();
}
kmCall(0x806351c8, SaveRatingOnSectionExit);

void ReportCompRating(CompRating::Mode mode, u32 cr) {
    static const char *const modeNames[CompRating::MODE_COUNT] = {"rt", "ct", "vanilla"};
    char report[sizeof("mode=vanilla|mmr=4294967295")];
    snprintf(report, sizeof(report), "mode=%s|mmr=%u", modeNames[mode], cr);
    Report("wl:mkw_mmr", report);
}

// The server only overwrites the local CR when it is higher, otherwise the local CR is reported back
void SyncCompRatings(const u32 *serverRatings) {
    // The server returns 100 for every mode when the pid has no CR entry yet
    const bool hasEntry = serverRatings[CompRating::MODE_RETRO] != CompRating::minRating || serverRatings[CompRating::MODE_CUSTOM] != CompRating::minRating
      || serverRatings[CompRating::MODE_VANILLA] != CompRating::minRating;
    for (u32 i = 0; i < CompRating::MODE_COUNT; ++i) {
        const CompRating::Mode mode = static_cast<CompRating::Mode>(i);
        const u32 local = CompRating::GetRating(mode);
        if (!hasEntry)
            CompRating::SetRating(mode, CompRating::defaultRating);
        else if (serverRatings[i] > local && serverRatings[i] <= CompRating::maxRating)
            CompRating::SetRating(mode, serverRatings[i]);
        else if (serverRatings[i] != local)
            ReportCompRating(mode, local);
    }
}

static void SaveAndReportRatings() {
    RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    RKSYS::LicenseMgr &license = save.licenses[save.curLicenseId];
    const u32 oldVR = license.vr.points;
    const u32 oldBR = license.br.points;
    const SectionId section = SectionMgr::sInstance->curSection->sectionId;
    const bool battle = section == SECTION_P1_WIFI_BT || section == SECTION_P2_WIFI_BT;
    const bool race = section == SECTION_P1_WIFI_VS || section == SECTION_P2_WIFI_VS;
    const bool useBR = ratedMatch.licenseId == save.curLicenseId ? ratedMatch.useBR : WW::UsesBR(battle);
    Pages::Leaderboard::SaveRatingsAndStats();
    // The native save chooses the destination by section even when the rating pool differs.
    if (race && useBR) {
        license.br.points = license.vr.points;
        license.vr.points = oldVR;
    } else if (battle && !useBR) {
        license.vr.points = license.br.points;
        license.br.points = oldBR;
    }
    if (ratedMatch.licenseId == save.curLicenseId)
        FinishRatedMatch();
    else if (license.vr.points != oldVR || license.br.points != oldBR)
        ReportRating(license.vr.points, license.br.points);
}
kmCall(0x8064f354, SaveAndReportRatings);
kmCall(0x8085d520, SaveAndReportRatings);

static void OnRatingReceived(s32 result, void *response, void *userdata) {
    RatingRequest *request = static_cast<RatingRequest *>(userdata);
    NHTTP::Res *res = static_cast<NHTTP::Res *>(response);
    int status = -1;
    u32 vr = 0, br = 0;
    u32 cr[CompRating::MODE_COUNT];
    bool hasCR = false;
    if (result == 0 && res != nullptr) {
        const int code = NHTTP::GetResultCode(res);
        if (code == 404) {
            status = code;
        } else if (code == 200) {
            char *body = nullptr;
            const int length = NHTTP::GetBodyAll(res, &body);
            Json::Value root, rating;
            if (length > 0 && Json::Parse(body, length, root) && Json::Find(root, "Rating", rating) && Json::Get(rating, "VR", vr) && Json::Get(rating, "BR", br) && vr <= RRRating::maxRating
              && br <= RRRating::maxRating) {
                status = code;
                Json::Value mmr;
                hasCR = Json::Find(rating, "MMR", mmr) && Json::Get(mmr, "RetroTracks", cr[CompRating::MODE_RETRO]) && Json::Get(mmr, "CustomTracks", cr[CompRating::MODE_CUSTOM])
                  && Json::Get(mmr, "Vanilla", cr[CompRating::MODE_VANILLA]);
            }
        }
    }
    if (res != nullptr)
        NHTTPDestroyResponse(res);
    FinishNHTTPRequest();

    {
        nw4r::ut::AutoInterruptLock lock;
        if (request->response != nullptr) {
            request->response->vr = vr;
            request->response->br = br;
            memcpy(request->response->cr, cr, sizeof(cr));
            request->response->hasCR = hasCR;
            request->response->status = status;
        }
    }
    NHTTPFree(request);
}

void StoreRatingUponConnection(int profileId) {
    RKSYS::Mgr &save = *RKSYS::Mgr::sInstance;
    if (profileId <= 0 || save.curLicenseId >= 4 || !PrepareNHTTPRequest())
        return;

    RKSYS::LicenseMgr &license = save.licenses[save.curLicenseId];
    RatingResponse response = {};
    RatingRequest *request = static_cast<RatingRequest *>(NHTTPAlloc(sizeof(RatingRequest), 0x20));
    if (request == nullptr)
        return;
    request->response = &response;
    char url[sizeof("http://" WWFC_DOMAIN "/api/mkw_rating?pid=2147483647")];
    snprintf(url, sizeof(url), "http://" WWFC_DOMAIN "/api/mkw_rating?pid=%d", profileId);
    void *httpRequest = NHTTPCreateRequest(url, NHTTP::NHTTP_REQMETHOD_GET, request->buffer, sizeof(request->buffer), reinterpret_cast<void *>(&OnRatingReceived), request);
    if (httpRequest == nullptr) {
        NHTTPFree(request);
        return;
    }
    MarkNHTTPRequestActive();
    if (NHTTPSendRequestAsync(httpRequest) < 0) {
        FinishNHTTPRequest();
        NHTTPFree(request);
        return;
    }

    // Keep the login callback on the network thread so it can report through GameSpy.
    const u64 start = OS::GetTime();
    while (response.status == 0 && OS::TicksToMilliseconds(OS::GetTime() - start) < 5000) VI::WaitForRetrace();
    {
        nw4r::ut::AutoInterruptLock lock;
        if (response.status == 0) {
            // A late completion still owns the HTTP buffer.
            request->response = nullptr;
            return;
        }
    }
    if (response.status < 0)
        return;

    const s32 difference = static_cast<s32>(response.vr) - static_cast<s32>(license.vr.points);
    // The server returns this pair before the first rating report.
    if (response.status == 200 && (response.vr != 5000 || response.br != 5000) && (difference < -500 || difference > 500)) {
        if (!RRRating::StoreRating(*save.rawRKSYS, profileId, response.vr, response.br))
            return;
        license.vr.points = response.vr;
        license.br.points = response.br;
    }
    ReportRating(license.vr.points, license.br.points);
    if (response.hasCR)
        SyncCompRatings(response.cr);
}

}  // namespace Network
}  // namespace Pulsar
