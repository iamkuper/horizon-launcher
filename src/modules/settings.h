#pragma once

#include "../../plugin/cover/clock.h"
#include "../../plugin/return/radio.h"

// Настройки лаунчера и их сохранение.

static constexpr int settingsCount = 12;
static constexpr int menuRows = 16;
// Верхний край первой строки на экранах настроек.
static constexpr int settingsTop = 88;
// Значения autoDownloadUpdates и autoInstallUpdates.
enum AutoUpdate { autoOff, autoOn, autoOnCharge };
struct Settings {
    int values[settingsCount] = {1, 0, 1, 1, 1, 2, 2, 0, 1, 1, 1, 0};
    int hideSystemApps = 0, ftpIdleTimeout = 5, fpsLimit = 1, hideEmptyCategories = 1,
        autoDownloadUpdates = 0, autoInstallUpdates = 0, showHiddenApps = 0, startAtBoot = 0,
        showClocks = 0, // Отладочная строка с частотами поверх интерфейса.
        gameClock = gameClock60, // Частота процессора в играх, значения из plugin/cover/clock.h.
        gameRadio = gameRadioPlane; // Сеть в играх, значения из plugin/return/radio.h.
};
// Выбирает один из двух поддерживаемых языков без диалога при первом запуске.
static int systemDefaultLanguage() {
#ifdef __vita__
    int language = -1;
    if (sceRegMgrSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &language) >= 0 &&
        language == SCE_SYSTEM_PARAM_LANG_RUSSIAN)
        return 1;
#else
    SDL_Locale *locales = SDL_GetPreferredLocales();
    bool russian = locales && locales[0].language &&
                   std::strcmp(locales[0].language, "ru") == 0;
    SDL_free(locales);
    if (russian)
        return 1;
#endif
    return 0;
}

static Settings defaultSettings() {
    Settings settings;
    settings.values[11] = systemDefaultLanguage();
    return settings;
}

static const char *settingKeys[] = {
    "start_category", "library_sort",   "animations",         "descriptions",
    "profile",        "dim_delay",      "dim_strength",       "auto_sleep",
    "ftp_auto",       "transfer_speed", "charging_animation", "language"};
static const char *settingNames[] = {"Start category",
                                     "Sort order",
                                     "Card animations",
                                     "Descriptions",
                                     "Profile",
                                     "Dim screen",
                                     "Dimming",
                                     "Auto sleep",
                                     "Automatic FTP",
                                     "Transfer speed",
                                     "Charging animation",
                                     "Language",
                                     "Rescan applications",
                                     "Restart Horizon",
                                     "About Horizon",
                                     "Version"};
static const int settingCounts[] = {6, 4, 2, 2, 2, 5, 6, 6, 2, 2, 2, 2};
static constexpr int localSettingCount = 34;
static const char *localSettingNames[] = {"System applications",
                                          "FTP idle timeout",
                                          "Frame rate",
                                          "Empty categories",
                                          "Clear cover cache",
                                          "Full reset",
                                          "Horizon version",
                                          "Automatically download updates",
                                          "Automatically install updates",
                                          "Storage space",
                                          "Hidden applications",
                                          "All applications",
                                          "Browser transfer",
                                          "Exit to LiveArea",
                                          "Start with the console",
                                          "Horizon plugins",
                                          "Show clock speeds",
                                          "Adaptive clock in games",
                                          "Wi-Fi in games"};
struct SettingGroup {
    const char *name;
    const int *rows;
    int count;
};
static const int settingsLibraryRows[] = {0, 1, 15, 25, 18};
static const int settingsAppearanceRows[] = {11, 3, 2, 17};
static const int settingsPowerRows[] = {5, 6, 7, 32, 31};
static const int settingsNetworkRows[] = {33, 22, 23, 27, 8, 16};
static const int settingsStorageRows[] = {24, 26, 12};
static const int settingsSystemRows[] = {21, 30, 29, 13, 28, 14, 20};
static const SettingGroup settingsGroups[] = {{"Library", settingsLibraryRows, 5},
                                              {"Screen & Interface", settingsAppearanceRows, 4},
                                              {"Power & Brightness", settingsPowerRows, 5},
                                              {"Network", settingsNetworkRows, 6},
                                              {"Storage", settingsStorageRows, 3},
                                              {"System", settingsSystemRows, 7}};
static constexpr int settingsGroupCount = sizeof(settingsGroups) / sizeof(settingsGroups[0]);

// Читает настройки и применяет значения по умолчанию для отсутствующих полей.
static Settings readSettings(const std::string &path) {
    Settings result = defaultSettings();
    bool hasFtpTimeoutMarker = false;
    std::ifstream f(path);
    if (!f) {
        f.clear();
        f.open(path + ".bak");
    }
    std::string key;
    int value;
    while (f >> key >> value) {
        for (int i = 0; i < settingsCount; i++)
            if (key == settingKeys[i] && value >= 0 && value < settingCounts[i])
                result.values[i] = value;
        if (key == "hide_system_apps" && value >= 0 && value < 2)
            result.hideSystemApps = value;
        else if (key == "show_hidden_apps" && value >= 0 && value < 2)
            result.showHiddenApps = value;
        else if (key == "ftp_idle_timeout" && value >= 0 && value < 6)
            result.ftpIdleTimeout = value;
        else if (key == "ftp_idle_timeout_configured" && value == 1)
            hasFtpTimeoutMarker = true;
        else if (key == "fps_limit" && value >= 0 && value < 2)
            result.fpsLimit = value;
        else if (key == "hide_empty_categories" && value >= 0 && value < 2)
            result.hideEmptyCategories = value;
        else if (key == "auto_download_updates" && value >= 0 && value < 3)
            result.autoDownloadUpdates = value;
        else if (key == "auto_install_updates" && value >= 0 && value < 3)
            result.autoInstallUpdates = value;
        else if (key == "start_at_boot" && value >= 0 && value < 2)
            result.startAtBoot = value;
        else if (key == "show_clocks" && value >= 0 && value < 2)
            result.showClocks = value;
        else if (key == "game_clock" && value >= 0 && value < gameClockModes)
            result.gameClock = value;
        else if (key == "game_wifi" && value >= 0 && value < gameRadioModes)
            result.gameRadio = value;
        else if (key == "auto_update" && value >= 0 && value < 2) {
            result.autoDownloadUpdates = value;
            result.autoInstallUpdates = value;
        }
    }
    // Старые версии сохраняли 0 (15 секунд), не отмечая,
    // менял ли пользователь значение. Используем новое значение по умолчанию.
    if (!hasFtpTimeoutMarker && result.ftpIdleTimeout == 0)
        result.ftpIdleTimeout = 5;
    return result;
}
// Сохраняет текущие настройки для следующего запуска.
static bool saveSettings(const std::string &path, const Settings &settings) {
    std::string temp = path + ".tmp";
    {
        std::ofstream f(temp, std::ios::trunc);
        if (!f)
            return false;
        for (int i = 0; i < settingsCount; i++)
            f << settingKeys[i] << ' ' << settings.values[i] << '\n';
        f << "hide_system_apps " << settings.hideSystemApps << '\n'
          << "show_hidden_apps " << settings.showHiddenApps << '\n'
          << "ftp_idle_timeout " << settings.ftpIdleTimeout << '\n'
          << "ftp_idle_timeout_configured 1\n"
          << "fps_limit " << settings.fpsLimit << '\n'
          << "hide_empty_categories " << settings.hideEmptyCategories << '\n'
          << "auto_download_updates " << settings.autoDownloadUpdates << '\n'
          << "auto_install_updates " << settings.autoInstallUpdates << '\n'
          << "start_at_boot " << settings.startAtBoot << '\n'
          << "show_clocks " << settings.showClocks << '\n'
          << "game_clock " << settings.gameClock << '\n'
          << "game_wifi " << settings.gameRadio << '\n';
        f.flush();
        if (!f) {
            f.close();
            std::remove(temp.c_str());
            return false;
        }
    }
    return replaceWithBackup(path, temp);
}
// Меняет автоскачивание (строка 22) или автоустановку (строка 23).
// Установка без скачивания невозможна, поэтому настройки связаны.
static void changeAutoUpdate(Settings &settings, int row, int direction) {
    int &value = row == 22 ? settings.autoDownloadUpdates : settings.autoInstallUpdates;
    value = (value + direction + 3) % 3;
    if (row == 23 && value != autoOff && settings.autoDownloadUpdates == autoOff)
        settings.autoDownloadUpdates = value;
    if (row == 22 && value == autoOff)
        settings.autoInstallUpdates = autoOff;
}
// Возвращает локализованное значение настройки.
static std::string settingValue(const Settings &settings, int row) {
    int value = row < settingsCount ? settings.values[row] : 0;
    if (row == 15)
        return tr(settings.hideSystemApps ? "Hide" : "Show");
    if (row == 16) {
        const char *options[] = {"15 seconds", "1 minute",   "3 minutes",
                                 "5 minutes",  "10 minutes", "Never"};
        return tr(options[settings.ftpIdleTimeout]);
    }
    if (row == 17)
        return settings.fpsLimit ? "60 FPS" : "30 FPS";
    if (row == 18)
        return tr(settings.hideEmptyCategories ? "Hide" : "Show");
    if (row == 21)
        return appVersion;
    if (row == 22 || row == 23) {
        const char *options[] = {"Off", "On", "While charging"};
        return tr(options[row == 22 ? settings.autoDownloadUpdates : settings.autoInstallUpdates]);
    }
    if (row == 25)
        return tr(settings.showHiddenApps ? "Show" : "Hide");
    if (row == 29)
        return tr(settings.startAtBoot ? "On" : "Off");
    if (row == 31)
        return tr(settings.showClocks ? "On" : "Off");
    if (row == 32) {
        const char *options[gameClockModes] = {"Off", "Target 60 FPS", "Target 30 FPS",
                                               "Always 500 MHz", "Always 444 MHz"};
        return tr(options[settings.gameClock]);
    }
    if (row == 33) {
        const char *options[gameRadioModes] = {"Wi-Fi on", "Wi-Fi off", "Airplane mode"};
        return tr(options[settings.gameRadio]);
    }
    if (row == 24)
        return formatSystemStorageLabel(readStorageInfo());
    if (row == 0)
        return tabNames[value];
    if (row == 1) {
        const char *order[] = {"Recent activity", "Alphabetical", "Play time", "Newest first"};
        return order[value];
    }
    if (row == 5) {
        const char *delay[] = {"Never",            "After 3 seconds",  "After 10 seconds",
                               "After 30 seconds", "After 60 seconds", "After 5 seconds"};
        return delay[value];
    }
    if (row == 6) {
        const char *strength[] = {"40%", "60%", "80%", "90%", "95%", "100%"};
        return strength[value];
    }
    if (row == 7) {
        const char *sleepOpt[] = {"System default", "1 minute",   "3 minutes",
                                  "5 minutes", "10 minutes", "15 minutes"};
        return sleepOpt[value];
    }
    if (row == 11)
        return value ? "Русский" : "English";
    return row < settingsCount ? (value ? "On" : "Off") : ">";
}
static std::string settingName(int row) {
    if (row >= 15 && row < localSettingCount)
        return tr(localSettingNames[row - 15]);
    return row >= 0 && row < (int)(sizeof(settingNames) / sizeof(settingNames[0]))
               ? tr(settingNames[row])
               : "";
}
static bool isSystemApplication(const App &app) {
    return app.id.rfind("NPXS", 0) == 0 || app.id.rfind("NPXM", 0) == 0;
}
