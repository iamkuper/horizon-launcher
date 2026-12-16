#pragma once

// Синхронизация большого каталога выполняется после первого кадра.
struct PsvitaAlivePrep {
    std::string source;
    std::vector<std::string> keys;
    SDL_Thread *thread = nullptr;
    std::atomic<bool> done{false};
    static int run(void *raw) {
        auto &prep = *static_cast<PsvitaAlivePrep *>(raw);
        startupMark("startup.psvitaalive.sync.begin");
        rebuildPsvitaAliveCache(prep.keys, prep.source);
        startupMark("startup.psvitaalive.sync.done");
        prep.done.store(true);
        SDL_Event event{};
        event.type = SDL_USEREVENT;
        SDL_PushEvent(&event);
        return 0;
    }
    void start(const std::vector<App> &apps, const std::string &path) {
        source = path;
        keys.clear();
        for (const auto &app : apps)
            if (app.id != storeId)
                keys.push_back(psvitaAliveKey(app));
        done.store(false);
        thread = SDL_CreateThread(run, "psvitaalive-sync", this);
        if (!thread)
            done.store(true);
    }
    void finish() {
        if (thread) {
            SDL_WaitThread(thread, nullptr);
            thread = nullptr;
        }
        keys.clear();
    }
    ~PsvitaAlivePrep() { finish(); }
};

// Каталог магазина не зависит от подготовки библиотеки и шрифта.
// Разбираем его в отдельном потоке, сохраняя порядок карточек.
struct StartupStorePrep {
    const char *path = nullptr;
    std::vector<StoreRelease> releases;
    SDL_Thread *thread = nullptr;
    std::atomic<bool> done{false};
    static int run(void *raw) {
        auto &prep = *static_cast<StartupStorePrep *>(raw);
        startupMark("startup.store.prepare.begin");
        prep.releases = readStoreReleases(prep.path);
        std::stable_sort(prep.releases.begin(), prep.releases.end(),
                         [](const StoreRelease &a, const StoreRelease &b) {
                             if (a.date.empty() != b.date.empty())
                                 return !a.date.empty();
                             return a.date > b.date;
                         });
        startupMark("startup.store.prepare.done");
        prep.done.store(true);
        SDL_Event event{};
        event.type = SDL_USEREVENT;
        SDL_PushEvent(&event);
        return 0;
    }
    void start(const char *catalogPath) {
        path = catalogPath;
        thread = SDL_CreateThread(run, "startup-store-prep", this);
        if (!thread)
            run(this);
    }
    std::vector<StoreRelease> take() {
        if (thread) {
            SDL_WaitThread(thread, nullptr);
            thread = nullptr;
        }
        return std::move(releases);
    }
    ~StartupStorePrep() {
        if (thread)
            SDL_WaitThread(thread, nullptr);
    }
};

// Замеры и подготовка данных при запуске.

// Пока VitaGL создаёт рендерер, выполняем подготовку на процессоре.
// Текстуры SDL создаём в основном потоке после готовности рендерера.
struct StartupCpuPrep {
    const char *fontPath = nullptr;
    const char *settingsPath = nullptr;
    const char *metaCachePath = nullptr;
    const char *appsCachePath = nullptr;
    const char *historyPath = nullptr;
    const char *resumePath = nullptr;
    const char *playTimePath = nullptr;
    const char *playSessionPath = nullptr;
    const char *categoriesPath = nullptr;
    const char *favoritesPath = nullptr;
    const char *catalogPath = nullptr;
    const char *homebrewCatalogPath = nullptr;
    const char *psvitaAlivePath = nullptr;
    bool prepareCachedApps = false;
    stbi_uc *fontPixels = nullptr;
    int fontW = 0, fontH = 0, fontChannels = 0;
    bool fontOk = false;
    Settings settings;
    std::unordered_map<std::string, MetaCacheEntry> metaCache;
    std::unordered_map<std::string, App> cachedMap;
    std::vector<App> apps;
    LaunchHistory history;
    ResumeSelection resume;
    PlayTimeMap playTimes;
    std::map<std::string, int> categories;
    std::set<std::string> favorites;

    static int run(void *raw) {
        auto &p = *static_cast<StartupCpuPrep *>(raw);
        startupMark("startup.cpu.prepare.begin");
        startupMark("settings.load.begin");
        p.settings = readSettings(p.settingsPath);
        russianUi = p.settings.values[11] == 1;
        startupMark("settings.loaded");
        startupMark("font.png.decode.begin");
        p.fontOk = stbi_info(p.fontPath, &p.fontW, &p.fontH, &p.fontChannels) && p.fontW == 1024 &&
                   p.fontH == 2000;
        if (p.fontOk)
            p.fontPixels = stbi_load(p.fontPath, &p.fontW, &p.fontH, &p.fontChannels, 4);
        p.fontOk = p.fontOk && p.fontPixels;
        if (p.fontOk)
            startupMark("font.png.decode.done");
        else
            startupMark("font.png.decode.failed");
        p.metaCache = loadMetaCache(p.metaCachePath);
        {
            char detail[48];
            std::snprintf(detail, sizeof(detail), "entries=%u", (unsigned)p.metaCache.size());
            startupMark("metadata.cache.loaded", detail);
        }
        startupMark("apps.cache.load.begin");
        p.cachedMap = loadAppsCacheMap(p.appsCachePath);
        {
            char detail[48];
            std::snprintf(detail, sizeof(detail), "entries=%u", (unsigned)p.cachedMap.size());
            startupMark("apps.cache.loaded", detail);
        }
        if (p.prepareCachedApps && !p.cachedMap.empty()) {
            startupMark("startup.apps.prepare.begin");
            p.apps.reserve(p.cachedMap.size());
            for (auto &kv : p.cachedMap)
                p.apps.push_back(std::move(kv.second));
            std::sort(p.apps.begin(), p.apps.end(),
                      [](const App &a, const App &b) { return a.title < b.title; });
            startupMark("startup.catalog.base.begin");
            applyCatalog(p.apps, p.catalogPath);
            startupMark("startup.catalog.base.done");
            startupMark("startup.catalog.homebrew.begin");
            applyCatalog(p.apps, p.homebrewCatalogPath);
            startupMark("startup.catalog.homebrew.done");
            startupMark("startup.catalog.psvitaalive.begin");
            applyPsvitaAliveCatalog(p.apps, p.psvitaAlivePath);
            startupMark("startup.catalog.psvitaalive.done");
            startupMark("startup.metadata.apply.begin");
            applyMetaCache(p.apps, p.metaCache);
            startupMark("startup.metadata.apply.done");
            customizeStore(p.apps);
            startupMark("startup.apps.prepare.done");
        }
        startupMark("local.state.load.begin");
        p.history = readHistory(p.historyPath);
        p.resume = readResumeSelection(p.resumePath);
        if (p.resume.category >= 0)
            std::remove(p.resumePath);
        p.categories = readCategories(p.categoriesPath);
        p.playTimes = readPlayTimes(p.playTimePath);
        finishPlaySession(p.playSessionPath, p.playTimePath, p.playTimes);
        {
            std::ifstream f(p.favoritesPath);
            std::string id;
            while (f >> id)
                if (validId(id))
                    p.favorites.insert(id);
        }
        startupMark("local.state.loaded");
        startupMark("startup.cpu.prepare.done");
        return 0;
    }
};
