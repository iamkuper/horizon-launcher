// Инициализация состояния, аргументов и ресурсов приложения.
perfTrace.begin();
StartupTrace startupLog;
startupTrace = &startupLog;
startupLog.begin();
traceAppTransition("launcher.start");
startupLog.mark("arguments.parse.begin");
bool shot = false, listOnly = false, classifyOnly = false, listDetails = false,
     testStorePreview = false, testControls = false, testRepeat = false, testCategory = false,
     testCapital = false, testTitle = false, testSignal = false, testStore = false,
     testIdle = false, testDim = false, testCharge = false, testWake = false, testLaunch = false,
     testHistory = false, testRate = false, transferPreview = false, testSettings = false,
     testLanguage = false;
std::string menuBackdrop, menuGame;
int menuItem = 0, menuClockMode = gameClock60, previewSettingsPage = 0, previewPluginDialog = 0;
bool menuDownload = false, previewPlane = false;
std::string shotPath, library, categoriesOverride, historyOverride, settingsOverride;
int maxFrames = 0;
// Аргументы командной строки используются для локального тестирования, снимков и проверки библиотеки. На Vita обычный запуск не требует аргументов.
for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--shot" && i + 1 < argc) {
        shotPath = argv[++i];
        shot = true;
    } else if (a == "--frames" && i + 1 < argc)
        maxFrames = std::atoi(argv[++i]);
    else if (a == "--library" && i + 1 < argc)
        library = argv[++i];
    else if (a == "--categories" && i + 1 < argc)
        categoriesOverride = argv[++i];
    else if (a == "--history" && i + 1 < argc)
        historyOverride = argv[++i];
    else if (a == "--settings" && i + 1 < argc)
        settingsOverride = argv[++i];
    else if (a == "--list")
        listOnly = true;
    else if (a == "--list-details") {
        listOnly = true;
        listDetails = true;
    } else if (a == "--classify")
        classifyOnly = true;
    else if (a == "--store-preview")
        testStorePreview = true;
    else if (a == "--test-controls")
        testControls = true;
    else if (a == "--test-repeat")
        testRepeat = true;
    else if (a == "--test-category")
        testCategory = true;
    else if (a == "--test-capital")
        testCapital = true;
    else if (a == "--test-title")
        testTitle = true;
    else if (a == "--test-signal")
        testSignal = true;
    else if (a == "--test-store")
        testStore = true;
    else if (a == "--test-idle")
        testIdle = true;
    else if (a == "--test-dim")
        testDim = true;
    else if (a == "--test-charge")
        testCharge = true;
    else if (a == "--test-wake")
        testWake = true;
    else if (a == "--test-launch")
        testLaunch = true;
    else if (a == "--test-history")
        testHistory = true;
    else if (a == "--test-rate")
        testRate = true;
    else if (a == "--menu-preview" && i + 3 < argc) {
        // Кадр игры BMP, Title ID и выбранный пункт.
        menuBackdrop = argv[++i];
        menuGame = argv[++i];
        menuItem = std::atoi(argv[++i]);
    } else if (a == "--menu-download")
        menuDownload = true;
    else if (a == "--airplane-preview")
        previewPlane = true;
    else if (a == "--transfer-preview")
        transferPreview = true;
    else if (a == "--plugin-dialog" && i + 1 < argc)
        previewPluginDialog = std::max(0, std::min(3, std::atoi(argv[++i])));
    else if (a == "--settings-page" && i + 1 < argc)
        previewSettingsPage = std::max(0, std::atoi(argv[++i]));
    else if (a == "--test-settings")
        testSettings = true;
    else if (a == "--test-language")
        testLanguage = true;
}
startupLog.mark("arguments.parse.done");

// Быстрые проверки завершаются до создания окна и рендерера. Каждая возвращает код ошибки при несовпадении результата.
if (testRate) {
    bool ok = transferRate(0) == "0 KB/s" && transferRate(850 * 1024) == "850 KB/s" &&
              transferRate(2.4 * 1024 * 1024) == "2.4 MB/s";
    fprintf(stderr, "rate: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 2;
}
if (testHistory) {
    std::vector<App> apps;
    apps.push_back({storeId, "Store", "gd", 0, true});
    apps.push_back({"GAME00001", "Alpha", "gd", 0, true});
    apps.push_back({"GAME00002", "Beta", "gd", 0, true});
    apps.push_back({"GAME00003", "Gamma", "gd", 0, true});
    LaunchHistory history = {{"GAME00001", {100, 1}}, {"GAME00002", {99, 3}}, {storeId, {999, 10}}};
    std::vector<int> visible = {0, 1, 2, 3};
    sortRecent(visible, apps, history, 1);
    bool ok = visible == std::vector<int>({0, 1, 2, 3});
    visible = {0, 1, 2, 3};
    sortRecent(visible, apps, history, 0);
    ok = ok && visible == std::vector<int>({0, 1, 2, 3});
    // Порядок по названию не зависит от регистра, свое название важнее исходного.
    apps[1].title = "яблоко", apps[2].title = "Арбуз", apps[3].title = "beta";
    apps[1].dirMtime = 5, apps[2].dirMtime = 9, apps[3].dirMtime = 7;
    auto sorted = [&](int order, const std::map<std::string, std::string> &names = {}) {
        visible = {0, 1, 2, 3};
        sortLibrary(visible, apps, history, {{"GAME00003", 60}, {"GAME00001", 600}}, names, order, 0);
        return visible;
    };
    ok = ok && sorted(sortByActivity) == std::vector<int>({0, 1, 2, 3}) &&
         sorted(sortByName) == std::vector<int>({0, 3, 2, 1}) &&
         sorted(sortByName, {{"GAME00001", "Alpha"}}) == std::vector<int>({0, 1, 3, 2}) &&
         sorted(sortByPlayTime) == std::vector<int>({0, 1, 3, 2}) &&
         sorted(sortByNewest) == std::vector<int>({0, 2, 3, 1});
    // Скопированный VPK не имеет даты папки, для него берем время появления.
    apps[1].isVpk = true, apps[1].dirMtime = 0;
    ok = ok && sorted(sortByNewest) == std::vector<int>({0, 1, 2, 3});
    fprintf(stderr, "history order: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 2;
}
if (testCharge) {
    bool ok = chargePulseIndex(0, true) == 0 && chargePulseIndex(400, true) == 1 &&
              chargePulseIndex(800, true) == 2 && chargePulseIndex(1200, true) == 3 &&
              chargePulseIndex(0, false) == 2 && chargePulseIndex(400, false) == 2 &&
              chargePulseIndex(1200, false) == 2;
    fprintf(stderr, "charge: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 2;
}
if (testStore) {
    std::vector<App> apps;
    apps.push_back({"GAME00001", "Game", "gd", 0, true});
    apps.push_back({storeId, "Old name", "gd", 0, true});
    apps.push_back({"GAME00002", "Other", "gd", 0, true});
    // Встроенная карточка магазина существует независимо от результатов сканирования установленных приложений.
    customizeStore(apps);
    std::vector<int> rows = {0, 1, 2};
    pinStore(rows, apps, 1);
    bool c1 = rows[0] == 1, c2 = initialSelection(rows, apps, 1) == 1,
         c3 = scrollTarget(rows, apps, 1, 1) == cardStep, c4 = scrollTarget(rows, apps, 1, 0) == 0,
         c5 = apps[1].title == "Horizon Store";
    rows = {1};
    pinStore(rows, apps, 1);
    bool c6 = initialSelection(rows, apps, 1) == 0;
    rows = {0, 2};
    pinStore(rows, apps, 1);
    bool c7 = rows[0] == 0 && initialSelection(rows, apps, 1) == 0;
    rows = {0, 1};
    pinStore(rows, apps, 0);
    bool c8 = rows[0] == 1 && initialSelection(rows, apps, 0) == 1;
    bool ok = c1 && c2 && c3 && c4 && c5 && c6 && c7 && c8;
    fprintf(stderr, "store: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 2;
}
if (testSignal) {
    bool ok = wifiBars(-1) == -1 && wifiBars(0) == 1 && wifiBars(25) == 1 && wifiBars(26) == 2 &&
              wifiBars(50) == 2 && wifiBars(51) == 3 && wifiBars(75) == 3 && wifiBars(76) == 4 &&
              wifiBars(100) == 4 && wifiBars(101) == -1;
    fprintf(stderr, "signal: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 2;
}
if (testTitle) {
    bool ok = cleanTitle("Game (En,Fr,De) [USA]") == "Game" &&
              cleanTitle("Game (Deluxe Edition)") == "Game (Deluxe Edition)" &&
              cleanTitle("Game (PS Vita)") == "Game" && cleanTitle("Game FULL GAME") == "Game" &&
              cleanTitle("Game (English, Japanese) (Remastered)") == "Game (Remastered)";
    fprintf(stderr, "title: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 2;
}
if (testCapital) {
    bool ok = capitalizeDescription("компьютерная игра") == "Компьютерная игра" &&
              capitalizeDescription("  ёж") == "  Ёж" && capitalizeDescription("game") == "Game" &&
              capitalizeDescription("Already") == "Already";
    fprintf(stderr, "capital: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 2;
}
if (testRepeat) {
    DirectionRepeat r;
    r.press(1, 100);
    bool ok = r.poll(449) == 0 && r.poll(450) == 1 && r.poll(569) == 0 && r.poll(570) == 1;
    r.release(1);
    ok = ok && r.poll(1000) == 0;
    r.press(-1, 1000);
    ok = ok && r.poll(1350) == -1;
    fprintf(stderr, "repeat: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 2;
}
if (listOnly || classifyOnly) {
    auto items = scan(library);
    customizeStore(items);
    auto overrides = readCategories(categoriesOverride);
    for (const auto &a : items) {
        auto it = overrides.find(a.id);
        int group = it == overrides.end() ? appCategory(a) : it->second;
        if (listDetails)
            printf("%s\t%s\t%s\t%s\n", a.id.c_str(), a.title.c_str(), a.category.c_str(),
                   a.description.c_str());
        else
            printf("%s\t%s\t%s\n", a.id.c_str(), a.title.c_str(),
                   classifyOnly ? tabNames[group] : a.category.c_str());
    }
    return 0;
}

#ifdef __vita__
#ifndef HORIZON_GXM
vglSetupCustomSplashscreen(nullptr, nullptr, blankSplash, GL_TRUE);
vglSetCustomSplashscreenHashColor(0.f, 0.f, 0.f, 0.f);
#endif
VitaNetworkBootstrap networkBootstrap;
#endif

SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
// Разрешаем системному таймеру Vita работать без постоянного PowerTick от SDL.
SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
startupLog.mark("sdl.init.begin");
if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
    fprintf(stderr, "SDL: %s\n", SDL_GetError());
    return 1;
}
startupLog.mark("sdl.init.done");
#ifdef __vita__
PowerLifecycle powerLifecycle;
powerLifecycle.start();
CURLcode curlGlobalResult = curl_global_init(CURL_GLOBAL_DEFAULT);
char curlGlobalDetail[96];
std::snprintf(curlGlobalDetail, sizeof(curlGlobalDetail), "rc=%d (%s)", (int)curlGlobalResult,
              curl_easy_strerror(curlGlobalResult));
startupLog.mark("curl.global_init", curlGlobalDetail);
const char *fontPath = "app0:assets/font.png";
const char *categoriesPath = HORIZON_DATA_DIR "/categories.txt";
const char *historyPath = HORIZON_DATA_DIR "/last_launches.txt";
storeVersions.init(HORIZON_DATA_DIR "/store_versions.tsv");
const char *resumePath = HORIZON_DATA_DIR "/resume_selection.txt";
const char *playTimePath = HORIZON_DATA_DIR "/playtime.tsv";
const char *playSessionPath = HORIZON_DATA_DIR "/play_session.txt";
const char *settingsPath = HORIZON_DATA_DIR "/settings.txt";
const char *appsCachePath = HORIZON_DATA_DIR "/apps_cache.tsv";
const char *metaCachePath = HORIZON_DATA_DIR "/meta_cache.tsv";
const char *metaCheckPath = HORIZON_DATA_DIR "/meta_check_time.txt";
const char *selfReleasePath = HORIZON_DATA_DIR "/self_update.tsv";
const char *psvitaAlivePath = "app0:data/psvitaalive_metadata.tsv";
const char *storeCatalogPath = HORIZON_DATA_DIR "/store_catalog.tsv";
const char *storeAssetDir = HORIZON_DATA_DIR "/store_icons/";
sceIoMkdir(HORIZON_DATA_DIR "", 0777);
sceIoMkdir(HORIZON_DATA_DIR "/covers", 0777);
sceIoMkdir(HORIZON_DATA_DIR "/custom_covers", 0777);
// Папка с картинками пользователя лежит отдельно, чтобы полный сброс ее не удалял.
sceIoMkdir(userCoversDirectory, 0777);
SDL_SetHint("SDL_HINT_VITA_TOUCH_MOUSE_DEVICE", "0");
#else
const char *fontPath = "assets/font.png";
const char *categoriesPath = "categories.txt";
const char *historyPath = "last_launches.txt";
storeVersions.init("store_versions.tsv");
const char *resumePath = "resume_selection.txt";
const char *playTimePath = "playtime.tsv";
const char *playSessionPath = "play_session.txt";
const char *settingsPath = "settings.txt";
const char *appsCachePath = "apps_cache.tsv";
const char *metaCachePath = "meta_cache.tsv";
const char *metaCheckPath = "meta_check_time.txt";
const char *selfReleasePath = "self_update.tsv";
const char *psvitaAlivePath = "data/psvitaalive_metadata.tsv";
const char *storeCatalogPath = "data/store_catalog_cache.tsv";
const char *storeAssetDir = "data/store_icons/";
mkdir("assets/covers", 0755);
mkdir("assets/custom_covers", 0755);
mkdir(userCoversDirectory, 0755);
mkdir("data/store_icons", 0755);
#endif
if (!categoriesOverride.empty())
    categoriesPath = categoriesOverride.c_str();
if (!historyOverride.empty())
    historyPath = historyOverride.c_str();
if (!settingsOverride.empty())
    settingsPath = settingsOverride.c_str();
#ifdef __vita__
sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_STOP);
sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
#endif
#ifdef __vita__
SDL_Window *window = SDL_CreateWindow(HORIZON_APP_NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                      screenWidth, screenHeight, SDL_WINDOW_SHOWN);
#else
SDL_Window *window = SDL_CreateWindow(HORIZON_APP_NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                      574, 321, SDL_WINDOW_SHOWN | SDL_WINDOW_ALLOW_HIGHDPI);
#endif
if (!window) {
    fprintf(stderr, "window: %s\n", SDL_GetError());
    return 1;
}
startupLog.mark("window.created");
// Подготовка данных на CPU может идти одновременно с созданием рендерера. SDL-текстуры создаются позже в основном потоке.
StartupCpuPrep startupPrep;
startupPrep.fontPath = fontPath;
startupPrep.settingsPath = settingsPath;
startupPrep.metaCachePath = metaCachePath;
startupPrep.appsCachePath = library.empty() ? appsCachePath : "";
startupPrep.historyPath = historyPath;
startupPrep.resumePath = resumePath;
startupPrep.playTimePath = playTimePath;
startupPrep.playSessionPath = playSessionPath;
startupPrep.categoriesPath = categoriesPath;
startupPrep.psvitaAlivePath = psvitaAlivePath;
startupPrep.prepareCachedApps = library.empty() && !shot && !testControls && !testCategory &&
                                !testIdle && !testLaunch && !testSettings && !testLanguage;
StartupStorePrep startupStorePrep;
bool storePrepStarted = false, storePrepConsumed = false;
startupLog.mark("startup.cpu.thread.create");
SDL_Thread *startupPrepThread =
    SDL_CreateThread(StartupCpuPrep::run, "startup-cpu-prep", &startupPrep);
LibraryLoader libLoader;
bool libAsync = libLoader.start();
#ifdef __vita__
if (networkBootstrap.start())
    startupLog.mark("network.init.queued");
else
    startupLog.mark("network.init.thread_failed");
#endif
#ifdef HORIZON_GXM
// Явный выбор драйвера отключает batching по умолчанию в SDL2.
// Объединяем команды текста и примитивов в один проход GXM.
SDL_SetHint(SDL_HINT_RENDER_BATCHING, "1");
int gxmDriver = -1;
for (int i = 0; i < SDL_GetNumRenderDrivers(); ++i) {
    SDL_RendererInfo info{};
    if (SDL_GetRenderDriverInfo(i, &info) == 0 && info.name &&
        std::strcmp(info.name, "VITA gxm") == 0) {
        gxmDriver = i;
        break;
    }
}
if (gxmDriver >= 0)
    renderer = SDL_CreateRenderer(window, gxmDriver, SDL_RENDERER_ACCELERATED);
#else
renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
if (!renderer)
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
#endif
if (!renderer) {
    fprintf(stderr, "renderer: %s\n", SDL_GetError());
    return 1;
}
startupLog.mark("renderer.created");
traceAppTransition("renderer.created");
#ifndef __vita__
SDL_RenderSetLogicalSize(renderer, screenWidth, screenHeight);
#endif
SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
SDL_RenderClear(renderer);
SDL_RenderPresent(renderer);
startupLog.mark("black.transition.frame.presented");
startupLog.mark("startup.cpu.join.begin");
if (startupPrepThread)
    SDL_WaitThread(startupPrepThread, nullptr);
else
    StartupCpuPrep::run(&startupPrep);
startupLog.mark("startup.cpu.join.done");
if (!startupPrep.fontOk) {
    fprintf(stderr, "font PNG is missing, invalid, or failed to decode\n");
    return 1;
}
int fontW = startupPrep.fontW, fontH = startupPrep.fontH;
stbi_uc *fontPixels = startupPrep.fontPixels;
SDL_Surface *font = SDL_CreateRGBSurfaceWithFormatFrom(fontPixels, fontW, fontH, 32, fontW * 4,
                                                       SDL_PIXELFORMAT_RGBA32);
if (!font) {
    stbi_image_free(fontPixels);
    fprintf(stderr, "font surface: %s\n", SDL_GetError());
    return 1;
}
startupLog.mark("font.texture.upload.begin");
fontTex = SDL_CreateTextureFromSurface(renderer, font);
SDL_FreeSurface(font);
GameMenu::keepFont(fontPixels, fontW, fontH);
stbi_image_free(fontPixels);
if (!fontTex) {
    fprintf(stderr, "font texture: %s\n", SDL_GetError());
    return 1;
}
SDL_SetTextureBlendMode(fontTex, SDL_BLENDMODE_BLEND);
SDL_SetTextureScaleMode(fontTex, SDL_ScaleModeLinear);
startupLog.mark("font.texture.upload.done");

// Каталог магазина не нужен для первого кадра библиотеки.
std::vector<StoreRelease> storeReleases;
#ifdef __vita__
sceIoMkdir(storeAssetDir, 0777);
#endif
std::vector<SDL_Texture *> storeCardTextures(storeReleases.size(), nullptr),
    storeTitleIcons(storeReleases.size(), nullptr);
std::vector<bool> storeCardRequested(storeReleases.size(), false),
    storeTitleIconRequested(storeReleases.size(), false);
std::set<size_t> storeResidentCards;
StoreCatalogSync storeCatalogSync;
std::string storeCheckPath = std::string(storeCatalogPath) + ".checked";
int64_t lastStoreCheckTime = readMetaCheckTime(storeCheckPath);
Uint32 networkChecksNotBefore = 0;
Uint32 downloadsRestoreNotBefore = 0;
constexpr Uint32 updatesRedrawMs = 100;
size_t updatesUiState = 0;
bool updatesWorking = false;
StoreIconLoader storeIconLoader;
storeIconLoader.start();
startupLog.mark("store.catalog.deferred");

startupLog.mark("background.mask.create.begin");
SDL_Texture *bgMask = createBackgroundGlowMask();
startupLog.mark("background.mask.create.done");
float bgCurR = 40.f, bgCurG = 60.f, bgCurB = 78.f;

Settings settings = startupPrep.settings;
const std::string profileIconPath =
#ifdef __vita__
    "app0:assets/profile-icon.png";
#else
    "assets/profile-icon.png";
#endif
startupLog.mark("profile.icon.load.begin");
SDL_Texture *profileIcon = pngTexture(profileIconPath);
startupLog.mark("profile.icon.load.done");
const std::string storeIntroIconPath =
#ifdef __vita__
    "app0:assets/horizon-store-icon.png";
#else
    "assets/horizon-store-icon.png";
#endif
SDL_Texture *storeIntroIcon = nullptr, *storeIntroGradient = nullptr;
auto ensureStoreIntroIcon = [&]() {
    if (!storeIntroIcon)
        storeIntroIcon = createStoreIntroLogo(storeIntroIconPath);
};

auto metaCache = std::move(startupPrep.metaCache);

std::vector<App> apps;
PsvitaAlivePrep psvitaAlivePrep;
bool psvitaAliveCheckRequested = true, psvitaAliveSyncRunning = false;
bool needAsyncScan = false;
bool pendingCacheCleanup = false;
std::string effectiveCachePath = library.empty() ? appsCachePath : "";
auto cachedMap = std::move(startupPrep.cachedMap);

if (!cachedMap.empty() && !shot && !testStorePreview && !testControls && !testCategory &&
    !testIdle && !testLaunch && !testSettings && !testLanguage) {
    apps = std::move(startupPrep.apps);
    if (libAsync)
        needAsyncScan = true;
    else
        pendingCacheCleanup = true;
} else if (libAsync && !shot && !testStorePreview && !testControls && !testCategory && !testIdle &&
           !testLaunch && !testSettings && !testLanguage) {
    needAsyncScan = true;
} else {
    apps = scan(library, effectiveCachePath);
    applyPsvitaAliveCatalog(apps, psvitaAlivePath);
    applyMetaCache(apps, metaCache);
    customizeStore(apps);
    pendingCacheCleanup = true;
}
applyStoreUpdates(apps, storeReleases);
{
    char detail[64];
    std::snprintf(detail, sizeof(detail), "count=%u cached=%u async_scan=%d", (unsigned)apps.size(),
                  (unsigned)cachedMap.size(), needAsyncScan ? 1 : 0);
    startupLog.mark("app.list.prepared", detail);
}
#ifndef __vita__
if (testStorePreview)
    customizeStore(apps);
#endif

std::map<std::string, App> storePendingCards;
// Карточки загрузок, для которых уже получена чёткая иконка магазина.
std::set<std::string> storeCoversReady;
Uint32 storeCoversCheckAt = 0;
// Возвращаем карточки незавершенных загрузок магазина после перезапуска.
auto addPendingStoreCard = [&](const UpdateJob &job) {
    if (!job.storeInstall || !validId(job.packageId) || storePendingCards.count(job.id))
        return false;
    App card;
    card.id = job.id;
    card.title = job.title;
    card.category = "HB";
    card.isVpk = true;
    card.packageTitleId = job.packageId;
    card.packagePath = UpdateService::storePackagePath(card.packageTitleId);
    card.packageVersion = job.version;
    setVpkFallbackDescription(card);
    storePendingCards[card.id] = card;
    apps.push_back(std::move(card));
    return true;
};
for (const auto &job : UpdateService::loadPendingJobs())
    addPendingStoreCard(job);
LaunchHistory launchHistory = std::move(startupPrep.history);
if (reconcileActivity(launchHistory, apps, {}, false))
    saveHistory(historyPath, launchHistory);
ResumeSelection resumeSelection = std::move(startupPrep.resume);
PlayTimeMap playTimes = std::move(startupPrep.playTimes);
std::map<std::string, int> categoryOverrides = std::move(startupPrep.categories);
std::string customNamesPath = std::string(categoriesPath) + ".names";
auto customNames = readCustomNames(customNamesPath);
// Скрытые приложения: Title ID. Формат файла общий с названиями.
std::string hiddenAppsPath = std::string(categoriesPath) + ".hidden";
auto hiddenApps = readCustomNames(hiddenAppsPath);
auto setHidden = [&](const std::string &id, bool hidden) {
    auto updated = hiddenApps;
    if (hidden)
        updated[id] = "1";
    else if (!updated.erase(id))
        return true;
    if (!saveCustomNames(hiddenAppsPath, updated))
        return false;
    hiddenApps = std::move(updated);
    return true;
};
auto leftOutOfLibrary = [&](const App &app) {
    return isOwnTitle(app.id) || isOwnTitle(app.packageTitleId) ||
           (settings.hideSystemApps && isSystemApplication(app)) ||
           (!settings.showHiddenApps && hiddenApps.count(app.id));
};
auto displayAppTitle = [&](const App &app) -> const std::string & {
    auto it = customNames.find(app.id);
    return it == customNames.end() ? app.title : it->second;
};
auto effectiveCategory = [&](const App &app) {
    auto it = categoryOverrides.find(app.id);
    return it == categoryOverrides.end() ? appCategory(app) : it->second;
};
std::vector<float> cardScales(apps.size(), .85f);
CoverAtlas coverAtlas;
coverAtlas.init(apps.size());
std::vector<bool> iconChecked(apps.size(), false);
std::vector<bool> diskPrewarmed(apps.size(), false);
int prewarmDoneCount = 0;
int prewarmTotalCount = 0;
auto recountPrewarm = [&]() {
    prewarmDoneCount = 0;
    prewarmTotalCount = 0;
    for (size_t i = 0; i < apps.size(); ++i) {
        if (apps[i].demo || apps[i].id == storeId) {
            diskPrewarmed[i] = true;
            continue;
        }
        prewarmTotalCount++;
        // Проверяем кеш обложек в фоновом потоке. Проверка каждого файла здесь
        // замедляла холодный запуск на больших картах памяти.
        diskPrewarmed[i] = false;
    }
};
recountPrewarm();

std::vector<int> cardPositions, cardSides;
CardLayoutState cardLayout;
bool layoutReset = true;
std::string pendingInstalledTitleId;
std::vector<int> visible;
int category = resumeSelection.category >= 0 ? resumeSelection.category : settings.values[0],
    selected = 0, old = -1;
float scroll = 0;
Uint32 shotStarted = SDL_GetTicks();
std::string notice, pendingUpdateId;
Uint32 noticeUntil = 0;
CoverLoader coverLoader;
bool coverAsync = coverLoader.start();
MetadataSync metaSync;
bool metaAsync = metaSync.start();
UpdateService updates;
bool updateAsync = updates.start();
bool pausedCardsAdded = false;
for (const auto &job : updates.pausedStoreJobs())
    pausedCardsAdded |= addPendingStoreCard(job);
if (pausedCardsAdded) {
    coverAtlas.init(apps.size());
    iconChecked.assign(apps.size(), false);
    cardScales.assign(apps.size(), .85f);
    diskPrewarmed.assign(apps.size(), false);
}
bool pausedDownloadsRestored = false;
SelfRelease selfRelease = readSelfRelease(selfReleasePath);
SelfUpdateCheck selfUpdateCheck;
Uninstaller uninstaller;
// Horizon Updater ставится заранее. Если кнопку нажали раньше, запускаем его сразу после установки.
UpdaterSetup updaterSetup;
bool updaterInstalled = UpdaterSetup::installed(), updaterCurrent = UpdaterSetup::current(selfRelease),
     updaterLaunchPending = false;
Uint32 nextUpdaterSetupAt = 0;
bool selfCheckManual = false; // Проверку запустил пользователь, нужен ответ на экране.
AppSizeLoader appSizes;
TrophyLoader trophyLoader;
trophyLoader.start();
Uint32 nextSelfCheckAt = 0;
bool selfPackageReady = selfUpdateAvailable(selfRelease) &&
                        UpdateService::fileSize(UpdateService::selfPackagePath(selfRelease.version)) > 0;
bool systemUiPausedDownloads = false;

int64_t lastMetaSyncTime = readMetaCheckTime(metaCheckPath);
Uint32 nextMetaSyncAt = SDL_GetTicks();
if (lastMetaSyncTime > 0) {
    int64_t age = (int64_t)time(nullptr) - lastMetaSyncTime;
    if (age < 0)
        age = 0;
    if (age < 900)
        nextMetaSyncAt += (Uint32)(900 - age) * 1000u;
}

// Доступность вкладок пересчитывается при изменении библиотеки.
std::array<bool, tabCount> categoryAvailability{};
auto rebuildCategoryAvailability = [&]() {
    categoryAvailability.fill(false);
    categoryAvailability[0] = true;
    for (const App &app : apps) {
        if (leftOutOfLibrary(app) || app.id == storeId)
            continue;
        int candidate = effectiveCategory(app);
        if (candidate >= 0 && candidate < tabCount)
            categoryAvailability[candidate] = true;
    }
};
auto categoryHasApps = [&](int candidate) {
    return candidate >= 0 && candidate < tabCount && categoryAvailability[candidate];
};
auto availableCategories = [&]() {
    std::vector<int> result;
    result.push_back(0);
    for (int candidate = 1; candidate < tabCount; candidate++) {
        if (settings.hideEmptyCategories && !categoryHasApps(candidate))
            continue;
        result.push_back(candidate);
    }
    return result;
};
auto primeVisibleCovers = [&](bool queueMissing = true) {
    if (visible.empty())
        return;
    startupLog.mark("covers.viewport.prime.begin");
    int cachedLoaded = 0;
    int begin = std::max(0, selected - 2), end = std::min((int)visible.size(), begin + 7);
    // Загружаем обложки RGB565 для первого видимого экрана.
    for (int j = begin; j < end; j++) {
        int index = visible[j];
        SDL_Surface *surface = decodeCoverSurface(apps[index]);
        if (surface) {
            coverAtlas.insert(index, surface, visible, 0, (int)visible.size());
            SDL_FreeSurface(surface);
            iconChecked[index] = true;
            cachedLoaded++;
        }
    }
    // Фоновая загрузка обложек позволяет не задерживать первый кадр. Готовые поверхности обрабатывает основной поток.
    if (queueMissing && coverAsync) {
        for (int j = begin; j < end; j++)
            if (j != selected) {
                int index = visible[j];
                if (!coverAtlas.has(index)) {
                    iconChecked[index] = true;
                    coverLoader.request(index, apps[index], false);
                }
            }
        if (selected >= begin && selected < end) {
            int index = visible[selected];
            if (!coverAtlas.has(index)) {
                iconChecked[index] = true;
                coverLoader.request(index, apps[index], false);
            }
        }
    }
    char detail[64];
    std::snprintf(detail, sizeof(detail), "cached=%d viewport=%d", cachedLoaded, end - begin);
    startupLog.mark("covers.viewport.prime.done", detail);
};
bool storeOpen = false;
std::unordered_set<std::string> storeInstalledIds;
StoreTitleCache storeTitleCache;
// Даем выбранной карточке наивысший приоритет в фоновой очереди.
auto queueVisibleCovers = [&]() {
    if (!coverAsync || visible.empty())
        return;
    int end = std::min((int)visible.size(), selected + 6);
    for (int j = end - 1; j >= std::max(0, selected - 2); --j) {
        int index = visible[j];
        if (!coverAtlas.has(index)) {
            iconChecked[index] = true;
            coverLoader.request(index, apps[index], false);
        }
    }
};
auto refresh = [&](bool entering = false, bool syncPrime = true, bool queueCovers = true) {
    rebuildCategoryAvailability();
    cardLayout.invalidate();
    if (storeOpen)
        storeInstalledIds = buildInstalledIds(apps);
    if (settings.hideEmptyCategories && !categoryHasApps(category))
        category = 0;
    visible.clear();
    for (size_t i = 0; i < apps.size(); i++) {
        if (leftOutOfLibrary(apps[i]))
            continue;
        if ((apps[i].isVpk && (category == 0 || effectiveCategory(apps[i]) == category)) ||
            (!apps[i].isVpk &&
             (category == 0 || effectiveCategory(apps[i]) == category || apps[i].id == storeId)))
            visible.push_back((int)i);
    }
    sortLibrary(visible, apps, launchHistory, playTimes, customNames, settings.values[1], category);
    selected = entering ? initialSelection(visible, apps, category)
                        : std::max(0, std::min(selected, (int)visible.size() - 1));
    if (entering) {
        scroll = scrollTarget(visible, apps, category, selected);
        layoutReset = true;
    }
    old = -1;
    if (entering && syncPrime)
        primeVisibleCovers();
    else if (entering && queueCovers)
        queueVisibleCovers();
};
// До первого кадра не декодируем обложки в основном потоке.
refresh(true, false, false);
auto refreshActivityOrder = [&]() {
    std::string id = (!visible.empty() && selected >= 0 && selected < (int)visible.size())
                         ? apps[visible[selected]].id
                         : "";
    refresh();
    for (size_t i = 0; i < visible.size(); ++i)
        if (apps[visible[i]].id == id) {
            selected = (int)i;
            break;
        }
    scroll = scrollTarget(visible, apps, category, selected);
    layoutReset = true;
};
if (resumeSelection.category >= 0) {
    auto it = std::find_if(visible.begin(), visible.end(),
                           [&](int index) { return apps[index].id == resumeSelection.appId; });
    if (it != visible.end()) {
        selected = (int)(it - visible.begin());
        scroll = scrollTarget(visible, apps, category, selected);
        layoutReset = true;
    }
}
// До первого кадра загружаем семь карточек текущей категории ровно один раз.
primeVisibleCovers(false);
bool startupCoversQueued = false;
auto changeCategory = [&](int direction) {
    auto categories = availableCategories();
    auto it = std::find(categories.begin(), categories.end(), category);
    int index = it == categories.end() ? 0 : (int)(it - categories.begin());
    index = (index + direction + (int)categories.size()) % (int)categories.size();
    category = categories[index];
    selected = 0;
    refresh(true, false);
};
auto announce = [&](const std::string &s) {
    notice = s;
    noticeUntil = SDL_GetTicks() + 3000;
};
auto downloadFooterLabel = [&](const UpdateProgress &p) {
    if (storePendingCards.count(p.id))
        return p.total ? formatDownloadProgress(p.received, p.total, russianUi)
                       : std::string(russianUi ? "Загрузка..." : "Downloading...");
    return std::string(russianUi ? "Загрузка обновления..." : "Downloading update...");
};
auto downloadPauseX = [&](const UpdateProgress &p) {
    return 78 + textWidth(downloadFooterLabel(p), 15) + 30;
};
auto pauseSelectedDownload = [&]() {
    if (!visible.empty())
        updates.pauseDownload(apps[visible[selected]].id);
};
auto queueUpdate = [&](App &a) {
    if (updates.isManuallyPaused(a.id)) {
        updates.resumeDownload(a.id);
        return;
    }
    if (storePendingCards.count(a.id))
        return;
    if (a.isVpk) {
        if (updates.enqueuePackage(a)) {
            notice.clear();
            noticeUntil = 0;
        } else
            announce(tr("Could not install VPK"));
        return;
    }
    if (!hasAvailableUpdate(a)) {
        announce(tr("No update available"));
        return;
    }
    if (!updates.hasDownloadedUpdate(a) && a.latestVpkUrl.empty()) {
        pendingUpdateId = a.id;
        notice.clear();
        noticeUntil = 0;
        const std::string &tid = metadataId(a);
        char detail[192];
        std::snprintf(detail, sizeof(detail),
                      "app=%s titleid=%s installed=%s latest=%s cached_url=0", a.id.c_str(),
                      tid.c_str(), a.version.c_str(), a.latestVersion.c_str());
        startupMark("update.link.request", detail);
        metaSync.request(metaCachePath, apps, tid);
        return;
    }
    if (updates.enqueue(a)) {
        pendingUpdateId.clear();
        notice.clear();
        noticeUntil = 0;
    } else
        announce(tr("Could not queue update"));
};
auto queueSelectedUpdate = [&]() {
    if (!visible.empty())
        queueUpdate(apps[visible[selected]]);
};
auto footerPositions = [&](int index, const UpdateProgress *frameProgress = nullptr) {
    int action = -1, cursor = 50;
    if (index < 0)
        return std::array<int, 3>{action, cursor, cursor + 25 + textWidth(tr("Move"), 15) + 34};
    const App &a = apps[index];
    UpdateProgress p = frameProgress ? *frameProgress : updates.snapshot();
    bool active = p.id == a.id && (p.phase == 1 || p.phase == 2),
         queued = updates.isQueued(a.id) && !active;
    if (active)
        return std::array<int, 3>{action, cursor, cursor + 25 + textWidth(tr("Move"), 15) + 34};
    if (a.isVpk) {
        action = cursor;
        cursor += 25 + textWidth(queued ? tr("Installation queued") : tr("Install"), 15) + 34;
    } else {
        cursor += 25 + textWidth(tr(updates.isIncomplete(a.id) ? "Install" : "Open"), 15) + 34;
        if (hasAvailableUpdate(a)) {
            action = cursor;
            std::string actionText =
                updates.hasDownloadedUpdate(a) ? tr("Install") : tr("Update");
            cursor += 25 + textWidth(queued ? tr("Update queued") : actionText, 15) + 34;
        }
    }
    return std::array<int, 3>{action, cursor, cursor + 25 + textWidth(tr("Move"), 15) + 34};
};
// Положение подсказки отмены в библиотеке или -1, если отменять нечего.
auto cancelPromptX = [&](int index, const UpdateProgress &p) {
    if (index < 0 || !updates.canCancel(apps[index].id))
        return -1;
    const std::string &id = apps[index].id;
    if (updates.isManuallyPaused(id))
        return 50 + 25 + textWidth(tr("Resume download"), 15) + 34;
    if (p.id == id && p.phase == 1)
        return downloadPauseX(p) + 25 + textWidth(tr("Pause download"), 15) + 34;
    if (!updates.isQueued(id))
        return -1;
    return footerPositions(index, &p)[2] + 25 + textWidth(tr("Configure"), 15) + 34;
};
// Загрузка, для которой открыто подтверждение отмены.
std::string cancelConfirmId, cancelConfirmTitle;
auto askCancelDownload = [&](const std::string &id, const std::string &title) {
    if (!updates.canCancel(id))
        return;
    cancelConfirmId = id;
    cancelConfirmTitle = title;
};
auto cancelSelectedDownload = [&]() {
    if (visible.empty())
        return;
    const App &a = apps[visible[selected]];
    askCancelDownload(a.id, displayAppTitle(a));
};
auto confirmCancelDownload = [&]() {
    if (!updates.cancelDownload(cancelConfirmId))
        announce("Could not cancel download");
    cancelConfirmId.clear();
};

if (needAsyncScan) {
    libLoader.request(library, effectiveCachePath, false);
    startupLog.mark("library.scan.queued");
}

bool powerSleepLock = false;
Uint32 sleepPowerChanged = SDL_GetTicks();
FtpService ftp;
WebTransfer webTransfer;
LocalName localName;
PowerClocks clocks;
#ifdef __vita__
bool powerSuspended = false;
Uint32 powerSuspendedAt = 0;
#endif
Uint32 statsFrom = SDL_GetTicks(), statsNext = 0, lastWork = 0;
int statsFrames = 0;
float statsFps = 0;
Uint32 lastInput = SDL_GetTicks() - (testDim ? 10001u : 0u), lastPresent = 0;
StorageInfo storageInfo;
bool storageInitialized = false;
Uint32 nextStorageUpdate = SDL_GetTicks() + 15000;
Uint32 nextPowerTick = 0;
SystemPowerTimers systemTimers;
systemTimers.recoverSleep();
systemTimers.readSleep();
systemTimers.takeDim();
// Незадолго до штатного сна Horizon сам закрывает сеть и перестает рисовать.
bool sleepSoon = false;
Uint32 sleepBlockedAt = SDL_GetTicks();
bool storeSearchFocused = true, storeKeyboardOpen = false,
     storeKeyboardSeen = false, storeSearchReplaceOnInput = false;
int storeIntroPhase = 0;
Uint32 storeIntroStarted = 0, storeRevealStarted = 0;
SDL_Rect storeIntroFrom{cardX, cardY, cardSize, cardSize};
Uint32 storeKeyboardStart = 0, nextStoreNavRepeat = 0, nextStoreCategoryRepeat = 0;
int storeSelection = 0, storeCategorySelected = 0, storeNavRepeat = 0, storeCategoryRepeat = 0;
float storeScrollY = 0.f, storeCategoryScroll = 0.f;
std::string storeSearch;
std::vector<size_t> storeFiltered;
std::vector<int> storeReleaseRows(storeReleases.size(), -1);
std::vector<std::string> storeCategories{"new", "all"};
std::string storeNewFrom;
auto rebuildStoreCategories = [&](const std::string &keep) {
    std::map<std::string, size_t> counts;
    for (const auto &release : storeReleases)
        if (!release.category.empty())
            counts[release.category]++;
    storeNewFrom = storeNewSince(storeReleases);
    storeCategories = {"new", "all"};
    std::vector<std::pair<std::string, size_t>> ranked(counts.begin(), counts.end());
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto &a, const auto &b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    for (const auto &entry : ranked)
        storeCategories.push_back(entry.first);
    auto it = std::find(storeCategories.begin(), storeCategories.end(), keep);
    storeCategorySelected = it == storeCategories.end() ? 0 : (int)(it - storeCategories.begin());
};
rebuildStoreCategories("new");
int storeDetail = -1, storeDetailScroll = 0, storeGalleryScroll = 0;
constexpr int galleryW = 336, galleryH = 189, galleryStep = 348;
std::map<std::string, SDL_Texture *> storeGalleryTextures;
std::map<size_t, std::vector<MarkdownLine>> storeShortMarkdown;
std::vector<MarkdownLine> storeDetailMarkdown, storeRequirementsMarkdown;
std::vector<std::string> storeGalleryPaths, storeGalleryUrls;
auto clearStoreGallery = [&]() {
    for (auto &entry : storeGalleryTextures)
        SDL_DestroyTexture(entry.second);
    storeGalleryTextures.clear();
    storeGalleryPaths.clear();
    storeGalleryUrls.clear();
};
auto showStoreDetail = [&](int index) {
    if (index < 0 || index >= (int)storeReleases.size())
        return;
    storeDetail = index;
    storeDetailScroll = storeGalleryScroll = 0;
    clearStoreGallery();
    const auto &release = storeReleases[index];
    storeDetailMarkdown = markdownLayout(
        release.fullDescription.empty() ? release.description : release.fullDescription, 17, 850);
    storeRequirementsMarkdown = release.requirements.empty()
                                    ? std::vector<MarkdownLine>{}
                                    : markdownLayout(release.requirements, 17, 850);
    for (const auto &url : storeReleases[storeDetail].screenshots) {
        if (url.rfind("https://", 0) != 0)
            continue;
        std::string path = storeImageCachePath(storeAssetDir, storeReleases[storeDetail], url);
        path.replace(path.size() - 5, 5, ".thumb");
        storeGalleryPaths.push_back(path);
        storeGalleryUrls.push_back(url);
    }
    storeIconLoader.clearQueued();
    storeNavRepeat = 0;
};
auto openStoreDetail = [&]() {
    storageInfo = readStorageInfo();
    if (storeSelection >= 0 && storeSelection < (int)storeFiltered.size())
        showStoreDetail((int)storeFiltered[storeSelection]);
};
auto closeStoreDetail = [&]() {
    storeDetail = -1;
    clearStoreGallery();
};
auto moveStoreGallery = [&](int direction) {
    int limit = std::max(0, (int)storeGalleryPaths.size() * galleryStep - 12 - 860);
    storeGalleryScroll = std::max(0, std::min(limit, storeGalleryScroll + direction * galleryStep));
};
// Место, нужное открытому релизу вместе с очередью. Размеры файлов читаем, только когда что-то из этого изменилось.
struct StoreSpace {
    std::string id;
    uint64_t freeBytes = UINT64_MAX, needed = 0, reserved = 0;
    bool incomplete = false;
    std::map<std::string, bool> queued;
} storeSpace;
auto storeSpaceLow = [&]() {
    if (storeDetail < 0 || storeDetail >= (int)storeReleases.size() || !storageInfo.valid)
        return false;
    const auto &r = storeReleases[storeDetail];
    bool incomplete = updates.isIncomplete(r.id);
    auto queued = updates.queuedStoreInstalls();
    if (storeSpace.id != r.id || storeSpace.freeBytes != storageInfo.freeBytes ||
        storeSpace.incomplete != incomplete || storeSpace.queued != queued)
        storeSpace = {r.id,
                      storageInfo.freeBytes,
                      UpdateService::requiredSpace(r, incomplete),
                      UpdateService::reservedSpace(queued, storeReleases, r.id),
                      incomplete,
                      queued};
    // Без известного размера установку не блокируем.
    return storeSpace.needed && storeSpace.needed + storeSpace.reserved > storageInfo.freeBytes;
};
// Установленное приложение открытого релиза или nullptr.
auto storeInstalledApp = [&]() -> App * {
    if (storeDetail < 0 || storeDetail >= (int)storeReleases.size())
        return nullptr;
    const std::string &id = storeReleases[storeDetail].id;
    auto it = std::find_if(apps.begin(), apps.end(),
                           [&](const App &a) { return !a.isVpk && a.id == id; });
    return it == apps.end() || updates.isIncomplete(id) ? nullptr : &*it;
};
// Задание открытого релиза: обновление установленного приложения или новая установка.
auto storeDetailJob = [&]() -> std::string {
    if (storeDetail < 0 || storeDetail >= (int)storeReleases.size())
        return "";
    const std::string &id = storeReleases[storeDetail].id;
    return storeInstalledApp() ? id : UpdateService::storeJobId(id);
};
// Главная кнопка страницы релиза. Подсказка, нажатие и вид кнопки берут состояние отсюда.
enum class StoreAction { install, noSpace, open, update, busy };
auto storeAction = [&]() -> std::pair<StoreAction, std::string> {
    const App *app = storeInstalledApp();
    const std::string job = storeDetailJob();
    const UpdateProgress p = updates.snapshot();
    if (updates.isManuallyPaused(job))
        return {StoreAction::busy, tr("Download paused")};
    if (p.id == job && (p.phase == 1 || p.phase == 2 || p.phase == 5))
        return {StoreAction::busy, app ? (russianUi ? "Идёт обновление" : "Updating")
                                       : (russianUi ? "Идёт установка" : "Installing")};
    if (updates.isQueued(job) || storePendingCards.count(job))
        return {StoreAction::busy, russianUi ? "В очереди" : "Queued"};
    if (app)
        return hasAvailableUpdate(*app) ? std::make_pair(StoreAction::update, tr("Update"))
                                        : std::make_pair(StoreAction::open, tr("Open"));
    if (storeSpaceLow())
        return {StoreAction::noSpace, tr("Not enough space")};
    return {StoreAction::install, tr("Install")};
};
struct StoreFooterLayout {
    int install = -1, download = -1, cancel = -1, gallery = -1, back = 50;
};
auto storeDownloadState = [&]() {
    if (storeDetail < 0 || storeDetail >= (int)storeReleases.size())
        return 0;
    std::string id = storeDetailJob();
    if (updates.isManuallyPaused(id))
        return 2;
    UpdateProgress p = updates.snapshot();
    return p.id == id && p.phase == 1 ? 1 : 0;
};
auto storeDownloadAction = [&]() {
    if (storeDetail < 0)
        return;
    std::string id = storeDetailJob();
    if (storeDownloadState() == 2)
        updates.resumeDownload(id);
    else
        updates.pauseDownload(id);
};
auto cancelStoreDownload = [&]() {
    if (storeDetail >= 0 && storeDetail < (int)storeReleases.size())
        askCancelDownload(storeDetailJob(), storeReleases[storeDetail].title);
};
auto storeFooterLayout = [&]() {
    StoreFooterLayout layout;
    int x = 50;
    int downloadState = storeDownloadState();
    if (downloadState) {
        layout.download = x;
        x += 25 + textWidth(downloadState == 1 ? tr("Pause download") : tr("Resume download"), 15) + 30;
    }
    if (storeDetail >= 0 && updates.canCancel(storeDetailJob())) {
        layout.cancel = x;
        x += 25 + textWidth(tr("Cancel"), 15) + 30;
    }
    const auto action = storeAction();
    if (storeDetail >= 0 && action.first != StoreAction::busy) {
        layout.install = x;
        x += 25 + textWidth(action.second, 15) + 30;
    }
    if (storeGalleryPaths.size() > 2) {
        layout.gallery = x;
        x += 50 + textWidth(russianUi ? "Скриншоты" : "Screenshots", 15) + 30;
    }
    layout.back = x;
    return layout;
};
// Удаляет временную обложку карточки загрузки.
auto removeStoreCardCover = [&](const std::string &id) {
    App card;
    card.id = id;
    std::remove(artPath(card, "covers").c_str());
    storeCoversReady.erase(id);
};
// Убирает карточку отмененной загрузки магазина.
auto removeStoreCard = [&](const std::string &id) {
    removeStoreCardCover(id);
    storePendingCards.erase(id);
    auto it = std::find_if(apps.begin(), apps.end(), [&](const App &a) { return a.id == id; });
    if (it == apps.end())
        return;
    // Фоновый поток обложек обращается к карточкам по индексу.
    if (coverAsync) {
        coverLoader.pauseAndWait();
        coverLoader.clear();
        coverLoader.resume();
    }
    apps.erase(it);
    coverAtlas.init(apps.size());
    iconChecked.assign(apps.size(), false);
    cardScales.assign(apps.size(), .85f);
    diskPrewarmed.assign(apps.size(), false);
    recountPrewarm();
    cardPositions.clear();
    cardSides.clear();
    if (launchHistory.erase(id))
        saveHistory(historyPath, launchHistory);
    refresh(true);
};
// Добавляет в библиотеку карточку задания магазина.
auto trackStoreJob = [&](const UpdateJob &job, const std::string &description) {
    // Фоновый поток обложек обращается к карточкам по индексу.
    if (coverAsync) {
        coverLoader.pauseAndWait();
        coverLoader.clear();
        coverLoader.resume();
    }
    if (!addPendingStoreCard(job))
        return;
    if (!description.empty()) {
        App &card = apps.back();
        card.description = description;
        card.localDescription = true;
        storePendingCards[job.id] = card;
    }
    // Маленькая иконка уже загружена страницей магазина. Чёткую получим в фоне.
    auto release = std::find_if(storeReleases.begin(), storeReleases.end(),
                                [&](const StoreRelease &r) { return r.id == job.packageId; });
    if (release != storeReleases.end())
        cacheStoreIconAsCover(job.id, *release, storeAssetDir);
    storeCoversCheckAt = 0;
    coverAtlas.init(apps.size());
    iconChecked.assign(apps.size(), false);
    cardScales.assign(apps.size(), .85f);
    diskPrewarmed.assign(apps.size(), false);
    recountPrewarm();
    cardPositions.clear();
    cardSides.clear();
    touchActivity(launchHistory, job.id);
    saveHistory(historyPath, launchHistory);
    refresh(true);
};
auto installStoreDetail = [&]() {
    if (storeDetail < 0 || storeDetail >= (int)storeReleases.size())
        return;
    const auto &r = storeReleases[storeDetail];
    std::string jobId = UpdateService::storeJobId(r.id);
    if (std::any_of(apps.begin(), apps.end(),
                    [&](const App &a) { return !a.isVpk && a.id == r.id &&
                                              !updates.isIncomplete(a.id); }) ||
        updates.isQueued(jobId) || storePendingCards.count(jobId))
        return;
    storageInfo = readStorageInfo();
    if (storeSpaceLow()) {
        announce((storeSpace.reserved ? (russianUi ? "Нужно с очередью " : "Need with queue ")
                                      : (russianUi ? "Нужно " : "Need ")) +
                 formatStoreSize(storeSpace.needed + storeSpace.reserved) +
                 (russianUi ? ", свободно " : ", free ") + formatStoreSize(storageInfo.freeBytes));
        return;
    }
#ifdef __vita__
    UpdateJob job;
    if (updates.isIncomplete(r.id)) {
        if (updates.enqueueIncomplete(r.id, job))
            trackStoreJob(job, r.description);
        return;
    }
    if (!updates.enqueueStore(r)) {
        announce(russianUi ? "Не удалось добавить загрузку" : "Could not queue download");
        return;
    }
    job.id = jobId;
    job.title = r.title;
    job.packageId = r.id;
    job.version = r.version;
    job.storeInstall = true;
    trackStoreJob(job, r.description);
#else
    announce(russianUi ? "Установка доступна на PS Vita" : "Installation is available on PS Vita");
#endif
};
auto rebuildStoreFilter = [&]() {
    storeFiltered.clear();
    std::string needle = lowerSearchText(storeSearch);
    std::string category = storeCategories.empty() ? "all" : storeCategories[storeCategorySelected];
    for (size_t i = 0; i < storeReleases.size(); ++i) {
        const auto &r = storeReleases[i];
        if (category == "new" ? storeNewFrom.empty() || r.date < storeNewFrom
                              : category != "all" && r.category != category)
            continue;
        if (needle.empty() || lowerSearchText(r.title).find(needle) != std::string::npos ||
            lowerSearchText(r.description).find(needle) != std::string::npos)
            storeFiltered.push_back(i);
    }
    storeReleaseRows.assign(storeReleases.size(), -1);
    for (size_t i = 0; i < storeFiltered.size(); ++i)
        storeReleaseRows[storeFiltered[i]] = (int)(i / storeGridColumns);
    storeSelection = 0;
    storeScrollY = 0.f;
};
rebuildStoreFilter();
auto ensureStoreCategoryVisible = [&]() {
    float x = storeListX;
    for (int i = 0; i < storeCategorySelected; i++)
        x += textWidth(storeCategoryLabel(storeCategories[i], russianUi), 13) + 27;
    float right =
        x + textWidth(storeCategoryLabel(storeCategories[storeCategorySelected], russianUi), 13) +
        27;
    if (x < storeListX + storeCategoryScroll)
        storeCategoryScroll = x - storeListX;
    if (right > storeListRight + storeCategoryScroll)
        storeCategoryScroll = right - storeListRight;
    float maxScroll = std::max(0.f, right - (float)storeListRight);
    storeCategoryScroll = std::max(0.f, std::min(storeCategoryScroll, maxScroll));
};
auto changeStoreCategory = [&](int direction) {
    if (storeCategories.empty())
        return;
    storeIconLoader.clearQueued();
    storeCategorySelected = (storeCategorySelected + direction + (int)storeCategories.size()) %
                            (int)storeCategories.size();
    rebuildStoreFilter();
    ensureStoreCategoryVisible();
};
Uint32 lastImeHeartbeat = 0, lastImeFrameHeartbeat = 0;
bool lastImeVisible = false;
auto startStoreSearchInput = [&](const char *trigger) {
    // В новинках мало релизов, поэтому ищем по всему каталогу.
    if (storeCategories[storeCategorySelected] == "new") {
        storeCategorySelected = 1;
        rebuildStoreFilter();
        ensureStoreCategoryVisible();
    }
    storeSearchFocused = true;
    storeKeyboardOpen = true;
    storeKeyboardSeen = false;
    storeKeyboardStart = SDL_GetTicks();
    storeNavRepeat = storeCategoryRepeat = 0;
#ifdef __vita__
    storeSearchReplaceOnInput = true;
#else
    storeSearchReplaceOnInput = false;
#endif
    char detail[96];
    std::snprintf(detail, sizeof(detail), "trigger=%s prior_query_len=%u",
                  trigger ? trigger : "unknown", (unsigned)storeSearch.size());
    startupLog.mark("store.search.open", detail);
    SDL_StartTextInput();
    lastImeVisible = SDL_IsScreenKeyboardShown(window) == SDL_TRUE;
    std::snprintf(detail, sizeof(detail), "shown_immediately=%d", lastImeVisible ? 1 : 0);
    startupLog.mark("store.search.start_text_input", detail);
};
