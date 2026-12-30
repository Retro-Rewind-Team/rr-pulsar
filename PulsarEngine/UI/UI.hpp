#ifndef _PULUI_
#define _PULUI_
#include <MarioKartWii/UI/Section/SectionMgr.hpp>
#include <MarioKartWii/UI/Ctrl/UIControl.hpp>
#include <Settings/SettingsParam.hpp>

namespace Pulsar {
namespace UI {

void ChangeImage(LayoutUIControl &control, const char *paneName, const char *tplName);
void SetCharacterSelectIcon(LayoutUIControl *control, const char *paneName, const char *picturePane);
const wchar_t *GetCustomMsg(s32 bmgId);
u32 GetCharacterNameBMGId(u32 character, bool useGenericMiiName, u32 playerId, bool isAward = false);
u32 GetCharacterAuthorBMGId(u32 character, u32 slot);
bool SetCustomCharacterAuthorMessage(LayoutUIControl &control, u32 bmgId);
void UnbindRLMC(lyt::Material *mat);
void ResetMatColor(lyt::Pane *pane, u32 color);
void ResetFroomSettingsPreviewShown();
bool AdvanceFroomSettingsPreview(Settings::SettingsPageId &page);
/*Expanded pages: (do not necessitate a PulPageId)
-ExpGhostSelect
-ExpFroom
-ExpFroomMessages (only static variables)
-ExpOptions
-ExpSinglePlayer
-ExpWFCMain
-ExpVR
-ExpCharacterSelect
-ExpKartSelect
-ExpBattleKartSelect
-ExpMultiKartSelect

*/
enum PulPageId {
    PULPAGE_INITIAL = 0x100,
    PULPAGE_CHOOSENEXT = PULPAGE_INITIAL,
    PULPAGE_VARIANTSELECT,
    PULPAGE_ROOMKICK,
    PULPAGE_KORACEEND,
    PULPAGE_KOWINNER,
    PULPAGE_CUSTOMITEMS,
    PULPAGE_SETTINGS,
    PULPAGE_SETTINGSPAGESELECT,
    PULPAGE_BADGESELECT,
    PULPAGE_EXTENDEDTEAMSELECT,
    PULPAGE_EXTENDEDTEAMS_RESULT_TOTAL,
    PULPAGE_EXTENDEDTEAMS_RESULT_TOTAL_IRREGULAR,
    PULPAGE_VRLEADERBOARD,
    PULPAGE_TRANSMISSIONSELECT,
    PULPAGE_CUSTOMENGINECLASS,
    PULPAGE_REGION,
    PULPAGE_CHARACTERRESTRICTION,
    PULPAGE_VEHICLERESTRICTIONWEIGHT,
    PULPAGE_VEHICLERESTRICTION,
    PULPAGE_MULTITRANSMISSIONSELECT,
    PULPAGE_TTPRACTICESELECT,
    PULPAGE_TTPRACTICECONFIRM,
    PULPAGE_TAG,
    PULPAGE_TAGUNLOCK,

    PULPAGE_MAX = PULPAGE_TAGUNLOCK - PULPAGE_INITIAL + 1
};

class ExpSection : public Section {  // u32 id -> either a standard pageId but can also be a PulPageId
public:
    static ExpSection *GetSection() {
        return reinterpret_cast<ExpSection *>(SectionMgr::sInstance->curSection);
    }

    static void CreatePages(ExpSection &self, SectionId id);
    void CreatePulPages();
    static void CreateAndInitPage(ExpSection &self, u32 id);
    static void SetNextPage(u32 id, u32 animDirection);
    static void DisposePulPages(SectionPad &pad, bool enablePointer);
    static void AddPageLayer(ExpSection &self, u32 id);
    static Page *AddPageLayerAnimatedReturnTopLayer(ExpSection &self, u32 id, u32 animDirection);

    template <class T>
    inline T *GetPulPage() const {
        static_assert(is_base_of<Page, T>::value, "Not a Page");
        return static_cast<T *>(this->pulPages[T::id - PULPAGE_INITIAL]);
    }

    template <class T>
    inline T *GetPulPage(PulPageId id) const {
        static_assert(is_base_of<Page, T>::value, "Not a Page");
        return static_cast<T *>(this->pulPages[id - PULPAGE_INITIAL]);
    }
    inline void SetPulPage(Page *t, PulPageId id) {
        this->pulPages[id - PULPAGE_INITIAL] = t;
    }

    Page *pulPages[PULPAGE_MAX];
    bool hasAutoVote;
};

// Simple enum of BMGs, making any change much easier as everything is centralized here
enum BMG {
    // vanilla
    BMG_PLEASE_WAIT_A_MOMENT = 0x401,
    BMG_SAVED_GHOST = 0x45b,
    BMG_FINISH = 0x4b5,
    BMG_SCORE_PTS = 0x521,
    BMG_SCORE_POINTS = 0x523,
    BMG_DISPLAY_TIME = 0x578,
    BMG_100CC = 0x58c,
    BMG_YES = 0x7d2,
    BMG_NO = 0x7d3,
    BMG_TIME_TRIALS = 0xbb9,
    BMG_GP_CLASS_BUTTONS = 0xbbe,

    BMG_GP_BOTTOM_TEXT = 0xd20,
    BMG_GP_GOLD_TROPHY = 0xd2a,
    BMG_GP_SILVER_TROPHY = 0xd2b,
    BMG_GP_BRONZE_TROPHY = 0xd2c,
    BMG_GP_RANK_3STARS = 0xd2d,
    BMG_GP_RANK_2STARS = 0xd2e,
    BMG_GP_RANK_1STAR = 0xd2f,
    BMG_GP_RANK_A = 0xd30,
    BMG_GP_RANK_B = 0xd31,
    BMG_GP_RANK_C = 0xd32,
    BMG_GP_RANK_D = 0xd33,
    BMG_GP_RANK_E = 0xd34,
    BMG_GP_RANK_F = 0xd35,  // unused
    BMG_GP_BLANK = 0xd36,

    BMG_CHOOSE_GHOST_DATA = 0xd4f,
    BMG_DISCONNECTED_FROM_OTHER_PLAYERS = 0xfb2,
    BMG_PLAY_GP = 0x100e,
    BMG_PLAY_TEAM_GP = 0x100f,
    BMG_RATING = 0x106a,  // vr/br value + "rating" under
    BMG_RACE_WITH11P = 0x10da,
    BMG_BATTLE_WITH6P = 0x10db,
    BMG_RANDOM_VOTE = 0x1101,
    BMG_READY_TO_RACE = 0x1105,
    BMG_PLAIN_NUMBER = 0x13f1,
    BMG_CHALLENGE_GHOST = 0x177b,
    BMG_WATCH_REPLAY = 0x177c,
    BMG_NUMBER = 0x2044,
    BMG_PERCENT_MENU = 0x2048,
    BMG_KICK_BOTTOM = 0x2179,
    BMG_KICK_CONFIRM = 0x217A,
    BMG_PLAYER_COUNT = 0x217B,
    BMG_KICK_ALL_CONFIRM = 0x217C,
    BMG_KICK_BUTTON = 0x217D,
    BMG_KICK_MESSAGE_BOTTOM = 0x217E,
    BMG_REGCUPS = 0x23f0,
    BMG_REGS = 0x2454,
    BMG_BATTLE = 0x2498,
    BMG_MII_NAME = 0x251d,
    BMG_TIMER_DIFF_MINUS = 0x25b3,
    BMG_TIMER_DIFF_PLUS = 0x25b4,
    BMG_ONLINE_RANK_START = 0x25ee,

    // race
    BMG_INFO_DISPLAY = 0x2700,
    BMG_TROPHY_EARNED = 0x2701,
    BMG_GP_RACE = 0x2702,
    BMG_CHOOSE_NEXT = 0x2703,
    BMG_RANDOM_TRACK = 0x2704,
    BMG_PERCENT_RACE = 0x2705,
    BMG_NUMBER_RACE = 0x2706,

    // Menu
    BMG_TT_MODE_BUTTONS = 0x2800,
    BMG_TT_MODE_BOTTOM_CUP = 0x2810,
    BMG_TT_MODE_BOTTOM_SINGLE = 0x2820,
    BMG_TT_BOTTOM_CUP_NOTROPHY = 0x282f,
    BMG_TT_BOTTOM_CUP = 0x2830,

    BMG_TT_BOTTOM_COURSE_NOTROPHY = 0x2831,
    BMG_TT_BOTTOM_COURSE = 0x2832,

    BMG_NO_TROPHY = 0x2833,
    BMG_TROPHY = 0x2834,

    BMG_FAV_GHOST = 0x2835,
    BMG_TRANSMISSION_SELECT = 0x2836,
    BMG_INSIDE_TRANSMISSION = 0x2837,
    BMG_OUTSIDE_TRANSMISSION = 0x2838,
    BMG_INSIDE_TRANSMISSION_BOTTOM = 0x2839,
    BMG_OUTSIDE_TRANSMISSION_BOTTOM = 0x283a,
    BMG_AUTOMATIC_DRIFT = 0x283b,
    BMG_AUTOMATIC_DRIFT_BOTTOM = 0x283c,
    BMG_HYBRID_DRIFT = 0xcea,
    BMG_HYBRID_DRIFT_BOTTOM = 0xd16,

    BMG_SELECT_GHOST = 0x2840,
    BMG_GHOST_SELECTED = 0x2841,
    BMG_GHOST_SELECTED_COUNTER = 0x2842,
    BMG_RANDOM_TROPHIES_MISSING = 0x2843,
    BMG_RANDOM_CUP = 0x2844,
    BMG_RANDOM_TROPHIES_MISSING_GCN = 0x2845,
    BMG_RANDOM_ALL_TROPHIES_GCN = 0x2846,
    BMG_DATE = 0x2847,
    BMG_NINTENDO = 0x2848,
    BMG_TEXT = 0x2849,
    BMG_TEAM_SELECT = 0x284a,
    BMG_ROOM_DENY = 0x284b,
    BMG_TOO_MANY_DENIES = 0x284c,
    BMG_CUSTOM_ENGINE_INSTRUCTION = 0x284f,

    BMG_VS_BUTTON = 0x6900,

    // Worldwides
    BMG_MAIN_MODES = 0x6901,
    BMG_OTHER_MODES = 0x6902,
    BMG_BATTLE_MODES = 0x6914,

    // Custom Track
    BMG_CT_BUTTON = 0x690c,

    // Regular Track
    BMG_REGULAR_BUTTON = 0x6907,

    // OTT
    BMG_OTT_WW_BOTTOM = 0x6903,
    BMG_OTT_BUTTON = 0x6904,
    BMG_OTT_PLAYING = 0x6905,
    BMG_OTT_TITLE_TEXT = 0x6906,
    BMG_OTT_TIME_DIFF = 0x2854,

    // 200cc
    BMG_200_WW_BOTTOM = 0x6908,
    BMG_200_BUTTON = 0x6909,
    BMG_200_PLAYING = 0x690a,
    BMG_200_TITLE_TEXT = 0x690b,

    // ItemRain
    BMG_ITEM_RAIN_WW_BOTTOM = 0x690d,
    BMG_ITEM_RAIN_BUTTON = 0x690e,
    BMG_ITEM_RAIN_PLAYING = 0x690f,
    BMG_ITEM_RAIN_TITLE_TEXT = 0x6910,

    // Battle
    BMG_BATTLE_WW_BOTTOM = 0x6915,
    BMG_BATTLE_BUTTON = 0x6916,
    BMG_BATTLE_TITLE_TEXT = 0x6917,

    // Elimination
    BMG_BATTLE_BUTTON_ELIM = 0x6919,
    BMG_BATTLE_WW_BOTTOM_ELIM = 0x691a,

    // RT
    BMG_TITLE_TEXT_RT = 0x6912,
    BMG_RETRO_PLAYING = 0x6956,

    // CT
    BMG_TITLE_TEXT_CT = 0x6913,
    BMG_CUSTOM_PLAYING = 0x6957,

    // Regs
    BMG_TITLE_TEXT_REGS = 0x691b,
    BMG_REGS_PLAYING = 0x6958,

    // BT
    BMG_TITLE_TEXT_BT = 0x6918,

    // VR Rating
    BMG_VR_RATING = 0x285e,
    BMG_BR_RATING = 0x6969,
    BMG_VR_MULTIPLIER = 0x6981,
    BMG_VR_WEEKEND = 0x6982,
    BMG_VR_MULTIPLIER_WEEKEND = 0x6983,
    BMG_VR_BONUS_ENDED = 0x6984,

    // VR Leaderboard
    BMG_VR_LEADERBOARD_BUTTON = 0x691c,

    // Settings pages
    BMG_SETTINGS_PAGE_RACE = 0x62f01,
    BMG_SETTINGS_PAGE_MENU = 0x62f03,
    BMG_SETTINGS_PAGE_ONLINE = 0x62f04,
    BMG_SETTINGS_PAGE_SOUND = 0x62f05,
    BMG_SETTINGS_PAGE_BATTLE = 0x62f06,
    BMG_SETTINGS_PAGE_FROOM1 = 0x62f07,
    BMG_SETTINGS_PAGE_FROOM2 = 0x62f08,
    BMG_SETTINGS_PAGE_OTT = 0x62f09,
    BMG_SETTINGS_PAGE_KO = 0x62f0a,
    BMG_SETTINGS_PAGE_EXTENDED_TEAMS = 0x62f0b,
    BMG_SETTINGS_PAGE_MISC = 0x62f0c,
    BMG_SETTINGS_PAGE_ITEMS = 0x62f0d,
    BMG_SETTINGS_PAGE_ROYALE = 0x62f0e,
    BMG_SETTINGS_PAGE_TTPRACTICE = 0x62f10,

    // Ranking
    BMG_RANKING_TEXT = 0x691d,
    BMG_RANKING_BADGE = 0x6967,
    BMG_RANKING_BUTTON = 0x62f0f,

    // Start Worldwide Message
    BMG_RETRO_START_MESSAGE = 0x6920,
    BMG_CUSTOM_START_MESSAGE = 0x6921,
    BMG_REGS_START_MESSAGE = 0x6922,
    BMG_200_START_MESSAGE = 0x6923,
    BMG_OTT_START_MESSAGE = 0x6924,
    BMG_ITEMRAIN_START_MESSAGE = 0x6925,

    // Custom Characters
    BMG_CUSTOM_CHARACTER_NAME_START = 0x6a00,
    BMG_CUSTOM_CHARACTER_AUTHOR_START = 0x7a00,
    BMG_CUSTOM_CHARACTER_IMAGE_START = 0x8a00,

    // Language
    BMG_LANGUAGE_RESET_REQUIRED = 0x295f,

    // KO
    BMG_KO_OUT = 0x2860,
    BMG_KO_WINNER = 0x2861,
    // these 3 need to follow each other
    BMG_KO_AVERAGE_PERCENT_TITLE = 0x2862,
    BMG_KO_TIME_DANGER_TITLE = 0x2863,
    BMG_KO_ALMOST_OUT_TITLE = 0x2864,

    BMG_KO_ELIM_START_NONE = 0x2865,
    BMG_KO_ELIM_START_SINGLE = 0x2866,
    BMG_KO_ELIM_START_DOUBLE = 0x2867,
    BMG_KO_ELIM_START_TRIPLE = 0x2868,
    BMG_KO_ELIM_START_QUADRUPLE = 0x2869,
    BMG_KO_RACEEND_SPECTATE = 0x286a,
    BMG_KO_RACEEND_QUIT = 0x286b,
    BMG_KO_TIE = 0x286c,

    BMG_SETTINGSBUTTON_BOTTOM = 0x2901,
    BMG_TEAMS_BOTTOM = 0x2910,

    // froom
    BMG_PLAY_OTT = 0x2914,
    BMG_PLAY_KO = 0x2915,
    BMG_PLAY_ROYALE = 0x291A,
    BMG_PLAY_OTTKO = 0x2916,
    BMG_PLAY_KOROYALE = 0x291B,
    BMG_PLAY_TEAM_OTT = 0x2917,
    BMG_PLAY_TEAM_KO = 0x2918,
    BMG_PLAY_TEAM_OTTKO = 0x2919,

    BMG_CUPS = 0x10000,
    BMG_TRACKS = 0x20000,
    BMG_AUTHORS = 0x30000,
    BMG_MUSIC_CREDITS = 0x170000,
    BMG_VARIANT_MUSIC_CREDITS = 0x620000,

    // ADD 0x50000 to all of these for YOUR settings, 0x52f01 = the button text etc...
    BMG_SETTINGS_BOTTOM = 0x2f10,
    BMG_SETTINGS_TITLE = 0x2f20,

    // Custom texts (extended teams, explanations, etc..)
    BMG_EXTENDEDTEAMS_EXPLANATION = 0x83337,
    BMG_EXTENDEDTEAMS_NONHOST_TITLE = 0x83338,
    BMG_EXTENDEDTEAMS_IRREGULAR_WARNING = 0x8333A,
    BMG_EXTENDEDTEAMS_TEAM_NAME = 0x83340,
    BMG_EXTENDEDTEAMS_WINNER = 0x83350,
    BMG_EXTENDEDTEAMS_PLAY = 0x83352,
    BMG_EXTENDEDTEAMS_START = 0x83353,

    BMG_REGION_BUTTON = 0x83360,
    BMG_REGION_SAVE = 0x83361,
    BMG_REGION_COUNTRY = 0x83362,
    BMG_REGION_USE_WII_LOCATION = 0x83363,
    BMG_REGION_DEFAULT_LOCATION = 0x83364,
    BMG_REGION_USES_WII_LOCATION = 0x83365,
    BMG_REGION_NO_SUBREGIONS = 0x83366,
    BMG_REGION_WII_LOCATION = 0x83367,
    BMG_REGION_CURRENT = 0x83368,
    BMG_REGION_PREVIEW = 0x83369,
    BMG_REGION_SAVED = 0x8336a,

    BMG_RESTRICTION_LIGHT = 0x1183370,
    BMG_RESTRICTION_MEDIUM = 0x1183371,
    BMG_RESTRICTION_HEAVY = 0x1183372,
    BMG_RESTRICTION_WEIGHT_BOTTOM = 0x1183373,
    BMG_CUSTOM_ITEMS_ALL_ENABLED = 0x1183374,
    BMG_CUSTOM_ITEMS_ALL_DISABLED = 0x1183375,
    BMG_CUSTOM_ITEMS_RANDOM = 0x1183376,

    BMG_TAG_BUTTON = 0x1183380,
    BMG_TAG_SHOW_COUNTRY = 0x1183381,
    BMG_TAG_UNLOCKED = 0x1183382,
    BMG_TAG_COUNTRY_HINT = 0x1183383,
    BMG_TAG_REQUIREMENT = 0x1183390,  // Indexed by Tag::Rule
    BMG_TAG_REQUIREMENT_SINGLE = 0x11833a0,
    BMG_TAG_BADGE_NAME = 0x11833b0,
    BMG_TAG_GHOST_MODE = 0x11833c0,
    BMG_TAG_VEHICLE = 0x11833c5,
    BMG_TAG_VEHICLE_SINGLE = 0x11833c7,
    BMG_TAG_STATS = 0x1183400,
    BMG_TAG_CT_TIMES = 0x1183418,
    BMG_TAG_VR_REQUIREMENT = 0x118341a,
    BMG_TAG_VR_PLACEMENT = 0x118341b,

    // Time Trial Mode Selection (Normal, Practice)
    BMG_TT_NORMAL_BUTTON = 0x6970,
    BMG_TT_PRACTICE_BUTTON = 0x6971,
    BMG_TT_NORMAL_BOTTOM = 0x6972,
    BMG_TT_PRACTICE_BOTTOM = 0x6973,
    BMG_TT_START_RACE_BUTTON = 0x6974,
    BMG_TT_PRACTICE_SETTINGS_BUTTON = 0x6975,
    BMG_TT_START_RACE_BOTTOM = 0x6976,
    BMG_TT_PRACTICE_SETTINGS_BOTTOM = 0x6977,
    BMG_TT_PRACTICE_REPLAYSPEED = 0x6980,
};

extern const char controlFolder[];
extern const char buttonFolder[];
extern const char raceFolder[];
extern const char bgFolder[];

}  // namespace UI
}  // namespace Pulsar

#endif
