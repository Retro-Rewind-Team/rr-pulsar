#include <Network/Comp/CompTeams.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <MarioKartWii/System/Random.hpp>
#include <UI/ExtendedTeamSelect/ExtendedTeamManager.hpp>
#include <PulsarSystem.hpp>

namespace Pulsar {
namespace Comp {

u8 localVote;
u8 format;
u8 teams[PLAYER_COUNT];
u8 votes[PLAYER_COUNT];
u32 ratings[PLAYER_COUNT];

bool IsTeamRace() {
    return IsLobbyActive() && format != FORMAT_NONE && format != FORMAT_FFA;
}

bool IsFormatVoteActive() {
    return IsLobbyActive() && format == FORMAT_NONE && !rejoining;
}

u32 GetPlayerCR(u8 aid) {
    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    if (aid == controller->subs[controller->currentSub].localAid)
        return CompRating::GetRating(GetRatingMode());
    return ratings[aid] != 0 ? ratings[aid] : CompRating::defaultRating;
}

// The VR and vote pages look up team colors by aid.
void SetPlayerTeams() {
    if (!IsTeamRace())
        return;
    UI::ExtendedTeamManager *manager = UI::ExtendedTeamManager::sInstance;
    for (u8 aid = 0; aid < PLAYER_COUNT; ++aid) {
        manager->SetPlayerIndexes(aid, aid * 2, aid, 0);
        manager->SetPlayerTeam(aid, static_cast<UI::ExtendedTeamID>(teams[aid]));
    }
}

void DecideFormat(const RKNet::ControllerSub &sub) {
    u8 votesPerFormat[FORMAT_COUNT] = {};
    u8 aids[PLAYER_COUNT];
    u32 playerCount = 0;
    for (u8 aid = 0; aid < PLAYER_COUNT; ++aid) {
        if ((sub.availableAids & (1 << aid)) == 0)
            continue;
        const u8 vote = aid == sub.localAid ? localVote : votes[aid];
        if (vote == 0)
            return;
        if (vote <= FORMAT_COUNT)
            ++votesPerFormat[vote - 1];
        aids[playerCount++] = aid;
    }

    u8 formats[FORMAT_COUNT];
    u32 formatCount = 0;
    u32 mostVotes = 0;
    for (u8 i = 0; i < FORMAT_COUNT; ++i) {
        if (votesPerFormat[i] == 0 || votesPerFormat[i] < mostVotes)
            continue;
        if (votesPerFormat[i] > mostVotes) {
            mostVotes = votesPerFormat[i];
            formatCount = 0;
        }
        formats[formatCount++] = i;
    }

    format = FORMAT_FFA;
    if (formatCount != 0) {
        Random random;
        format = formats[random.NextLimited(formatCount)];
    }

    memset(teams, 0, sizeof(teams));
    if (format != FORMAT_FFA) {
        // Place the highest rated players first, keeping aid order for equal ratings.
        u32 playerCR[PLAYER_COUNT];
        for (u32 i = 0; i < playerCount; ++i) {
            const u8 aid = aids[i];
            playerCR[aid] = GetPlayerCR(aid);
            u32 pos = i;
            while (pos > 0 && playerCR[aids[pos - 1]] < playerCR[aid]) {
                aids[pos] = aids[pos - 1];
                --pos;
            }
            aids[pos] = aid;
        }

        Random random;
        u8 colors[UI::TEAM_COUNT] = {0, 1, 2, 3, 4, 5};
        for (u32 i = UI::TEAM_COUNT; i > 1; --i) {
            const u32 other = random.NextLimited(i);
            const u8 color = colors[i - 1];
            colors[i - 1] = colors[other];
            colors[other] = color;
        }

        const u32 teamSize = playersPerTeam[format];
        const u32 teamCount = (playerCount + teamSize - 1) / teamSize;
        u32 teamCR[UI::TEAM_COUNT] = {};
        u8 teamSizes[UI::TEAM_COUNT] = {};
        for (u32 i = 0; i < playerCount; ++i) {
            u32 best = teamCount;
            u32 tied = 0;
            for (u32 team = 0; team < teamCount; ++team) {
                if (teamSizes[team] >= teamSize)
                    continue;
                if (best == teamCount || teamCR[team] < teamCR[best]) {
                    best = team;
                    tied = 1;
                } else if (teamCR[team] == teamCR[best] && random.NextLimited(++tied) == 0) {
                    best = team;
                }
            }
            const u8 aid = aids[i];
            teams[aid] = colors[best];
            teamCR[best] += playerCR[aid];
            ++teamSizes[best];
        }
    }

    System::sInstance->UpdateContext();
    SetPlayerTeams();
}

}  // namespace Comp
}  // namespace Pulsar
