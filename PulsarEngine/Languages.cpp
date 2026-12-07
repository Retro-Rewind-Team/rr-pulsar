#include <RetroRewind.hpp>

namespace Languages {

void RenameFont() {
    // Default 'F'
    FontRename = 0x46;

    Pulsar::Language currentLanguage = static_cast<Pulsar::Language>(Pulsar::Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_LANGUAGE));

    switch (currentLanguage) {
        case Pulsar::LANGUAGE_KOREAN:
            FontRename = 0x4B;  // 'K'
            break;
        default:
            // Keep default value
            break;
    }
}
BootHook FontHook(RenameFont, 4);

// Replace the language archives with the appropriate language suffix for certain archive files.
int SwitchLanguageArchives(char *path, u32 size, const char *format, const char *name, const char *suffix) {
    if (strcmp(suffix, ".szs") != 0 && (strcmp(name, "/Scene/UI/Race") == 0 || strcmp(name, "/Scene/UI/Award") == 0 || strcmp(name, "/Race/Common") == 0)) {
        Pulsar::Language currentLanguage = static_cast<Pulsar::Language>(Pulsar::Settings::Mgr::Get().GetSettingValue(Pulsar::Settings::SETTING_LANGUAGE));
        switch (currentLanguage) {
            case Pulsar::LANGUAGE_JAPANESE:
                suffix = "_J.szs";
                break;
            case Pulsar::LANGUAGE_FRENCH:
                suffix = "_F.szs";
                break;
            case Pulsar::LANGUAGE_GERMAN:
                suffix = "_G.szs";
                break;
            case Pulsar::LANGUAGE_DUTCH:
                suffix = "_D.szs";
                break;
            case Pulsar::LANGUAGE_SPANISHUS:
                suffix = "_AS.szs";
                break;
            case Pulsar::LANGUAGE_SPANISHEU:
                suffix = "_ES.szs";
                break;
            case Pulsar::LANGUAGE_FINNISH:
                suffix = "_FI.szs";
                break;
            case Pulsar::LANGUAGE_ITALIAN:
                suffix = "_I.szs";
                break;
            case Pulsar::LANGUAGE_KOREAN:
                suffix = "_K.szs";
                break;
            case Pulsar::LANGUAGE_RUSSIAN:
                suffix = "_R.szs";
                break;
            case Pulsar::LANGUAGE_TURKISH:
                suffix = "_T.szs";
                break;
            case Pulsar::LANGUAGE_CZECH:
                suffix = "_C.szs";
                break;
            default:
                break;
        }
    }
    return snprintf(path, size, format, name, suffix);
}
kmCall(0x8052a9d0, SwitchLanguageArchives);

}  // namespace Languages