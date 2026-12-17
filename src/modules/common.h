#pragma once

// Общие константы интерфейса и структуры данных.

static void startupMark(const char *stage, const char *detail = nullptr);

static constexpr int screenWidth = 960, screenHeight = 544;
static constexpr int storeListX = 50, storeListRight = 910, storeListY = 113,
                     storeListViewH = screenHeight - storeListY;
static constexpr int storeFilterY = 76, storeFilterH = 30, storeCardW = 279, storeCardH = 178,
                     storeCardStepX = 291, storeCardStepY = 186, storeGridColumns = 3,
                     storeGridPadX = 0, storeGridPadY = 8, storeCardRadius = 9,
                     storeTitleIconSize = 48, storeCardFadeH = storeCardH, storeFooterFadeH = 248;
// Единственное место с версией: отсюда ее берут интерфейс, сетевые запросы и скрипты сборки.
// Для проверки обновлений на Mac версию можно подменить: HORIZON_TEST_VERSION=0.8.4 ./build_mac.sh
#ifndef HORIZON_VERSION
#define HORIZON_VERSION "0.8.9"
#endif
static constexpr const char *appVersion = HORIZON_VERSION;
static constexpr int tabStartX = 76, tabY = 97, tabH = 34, tabGap = 13, tabPadding = 19,
                     tabFont = 14;
static constexpr int cardX = 50, cardY = 171, cardSize = 144, cardStep = 144;
static constexpr const char *storeId = "HZNSTR001";
static constexpr const char *selfTitleId = "VLCH00001";
static constexpr const char *updaterTitleId = "HZNUPDT01";
// Сам Horizon и Horizon Updater не показываем нигде в списках приложений.
static bool isOwnTitle(const std::string &id) { return id == selfTitleId || id == updaterTitleId; }
static constexpr const char *pkgjId = "PKGJ00000";
static const char *tabNames[] = {"All", "Homebrew", "Vita", "PSP", "PSOne", "App"};
static constexpr int tabCount = sizeof(tabNames) / sizeof(tabNames[0]);

// Лаунчер закрывается: фоновые сетевые запросы прерываются, чтобы не задерживать выход.
static std::atomic<bool> appClosing{false};

struct App {
    std::string id, title, category;
    uint32_t accent = 0;
    bool demo = false;
    bool localTitle = false, localDescription = false;
    bool isVpk = false;
    std::string packagePath, packageTitleId, packageVersion, version, latestVersion, latestVpkUrl;
    std::string imageRoot;
    std::string description;
    int64_t dirMtime = 0;
    std::vector<std::string> wrappedDesc;
    bool wrappedDescReady = false;
};
struct StoreRelease {
    std::string platform, id, title, version, icon, description, date, category, fullDescription,
        requirements, downloadUrl, gameFilesUrl, gameFilesPath;
    std::vector<std::string> subcategories, screenshots;
    uint64_t sizeBytes = 0, gameFilesBytes = 0;
};
