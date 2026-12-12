#include <Network/Comp/CompRaceResults.hpp>
#include <Network/Comp/CompTeams.hpp>
#include <MarioKartWii/RKNet/RKNetController.hpp>
#include <UI/ExtendedTeamSelect/ExtendedTeamManager.hpp>
#include <core/nw4r/ut/Misc.hpp>

namespace Pulsar {
namespace Comp {

static s32 CalcRatingChange(u32 playerCR, u32 score, u32 averageCR, const u32 *scores, const u32 *opponentCR, u32 count, bool reducedLoss) {
    if (count == 0)
        return 0;

    u32 better = 0;
    u32 tied = 0;
    float expected = 0.0f;
    for (u32 i = 0; i < count; ++i) {
        if (scores[i] > score)
            ++better;
        else if (scores[i] == score)
            ++tied;
        const float pair = 0.5f + (static_cast<float>(averageCR) - static_cast<float>(opponentCR[i])) / 20000.0f;
        expected += nw4r::ut::Max(0.05f, nw4r::ut::Min(0.95f, pair));
    }

    const float rank = static_cast<float>(better) + static_cast<float>(tied) * 0.5f;
    const float performance = 1.0f - rank / static_cast<float>(count);
    const float difference = performance - expected / static_cast<float>(count);
    float delta = difference * (difference >= 0.0f ? 350.0f : 250.0f);

    const float distance = static_cast<float>(playerCR - CompRating::minRating) / static_cast<float>(CompRating::maxRating - CompRating::minRating);
    delta *= delta >= 0.0f ? 0.25f + (1.0f - distance) * 0.75f : 0.25f + distance * 0.75f;

    if (delta >= 0.0f) {
        float maxGain = 10.0f;
        if (playerCR < 25000) {
            const float remaining = 1.0f - static_cast<float>(playerCR - CompRating::minRating) / static_cast<float>(25000 - CompRating::minRating);
            maxGain = 10.0f + 340.0f * remaining * remaining;
        }
        delta = nw4r::ut::Min(maxGain, delta);
    } else {
        float maxLoss = -250.0f;
        if (playerCR <= 500)
            maxLoss = -100.0f;
        else if (playerCR < 2500)
            maxLoss = -100.0f - 150.0f * static_cast<float>(playerCR - 500) / 2000.0f;
        delta = nw4r::ut::Max(maxLoss, delta);
        if (reducedLoss)
            delta *= 0.5f;
    }
    return static_cast<s32>(delta >= 0.0f ? delta + 0.5f : delta - 0.5f);
}

void FinishGP() {
    gpFinished = true;
    const bool teamRace = IsTeamRace();
    u32 teamScores[UI::TEAM_COUNT] = {};
    u32 teamCR[UI::TEAM_COUNT] = {};
    u32 teamSizes[UI::TEAM_COUNT] = {};
    if (teamRace) {
        for (u8 aid = 0; aid < PLAYER_COUNT; ++aid) {
            const Participant &player = participants[aid];
            if (!player.valid)
                continue;
            const u8 team = teams[aid];
            teamScores[team] += player.GetScore();
            teamCR[team] += player.cr;
            ++teamSizes[team];
        }
        for (u8 i = 0; i < UI::TEAM_COUNT; ++i) {
            if (teamSizes[i])
                teamCR[i] /= teamSizes[i];
        }
    }

    const s32 racesPlayed = lastResultsRace + 1;
    for (u8 aid = 0; aid < PLAYER_COUNT; ++aid) {
        Participant &player = participants[aid];
        if (!player.valid)
            continue;

        const u8 team = teams[aid];
        const u32 score = player.GetScore();
        u32 scores[PLAYER_COUNT];
        u32 opponentCR[PLAYER_COUNT];
        u32 count = 0;
        bool reducedLoss = false;
        for (u8 i = 0; i < PLAYER_COUNT; ++i) {
            if (i == aid || !participants[i].valid)
                continue;
            scores[count] = participants[i].GetScore();
            if (teamRace && teams[i] == team && score >= 85 && scores[count] * 3 <= score)
                reducedLoss = true;
            opponentCR[count++] = participants[i].cr;
        }

        s32 delta = CalcRatingChange(player.cr, score, player.cr, scores, opponentCR, count, reducedLoss);
        if (teamRace) {
            count = 0;
            for (u8 i = 0; i < UI::TEAM_COUNT; ++i) {
                if (i == team || !teamSizes[i])
                    continue;
                scores[count] = teamScores[i];
                opponentCR[count++] = teamCR[i];
            }
            delta += CalcRatingChange(player.cr, teamScores[team], teamCR[team], scores, opponentCR, count, reducedLoss);
            delta /= 2;
        }

        if (disconnectCount >= 4) {
            if (racesPlayed <= 4)
                delta = 0;
            else if (RACE_COUNT - racesPlayed > 4)
                delta = delta < 0 ? 0 : delta / 4;
        }
        const s32 cr = player.cr;
        player.ratingChange = nw4r::ut::Max<s32>(CompRating::minRating, nw4r::ut::Min<s32>(CompRating::maxRating, cr + delta)) - cr;
    }

    const RKNet::Controller *controller = RKNet::Controller::sInstance;
    const Participant &local = participants[controller->subs[controller->currentSub].localAid];
    if (local.valid)
        CompRating::SetRating(GetRatingMode(), local.cr + local.ratingChange);
}

}  // namespace Comp
}  // namespace Pulsar
