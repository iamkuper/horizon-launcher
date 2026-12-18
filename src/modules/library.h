#pragma once

// Сканирование библиотеки и хранение списка приложений.

// Версия V4 отбрасывает кеши с отображаемыми названиями вместо названий из SFO.
// Читает кеш библиотеки с индексом по Title ID.
static std::unordered_map<std::string, App> loadAppsCacheMap(const std::string &path) {
    std::unordered_map<std::string, App> out;
    if (path.empty())
        return out;
    std::ifstream f(path);
    if (!f) {
        f.clear();
        f.open(path + ".bak");
    }
    if (!f)
        return out;
    std::string header;
    if (!std::getline(f, header) || header != "VER\t4")
        return out;
    std::string line;
    while (std::getline(f, line)) {
        size_t p1 = line.find('\t');
        if (p1 == std::string::npos)
            continue;
        size_t p2 = line.find('\t', p1 + 1);
        if (p2 == std::string::npos)
            continue;
        size_t p3 = line.find('\t', p2 + 1);
        if (p3 == std::string::npos)
            continue;
        size_t p4 = line.find('\t', p3 + 1);
        if (p4 == std::string::npos)
            continue;
        size_t p5 = line.find('\t', p4 + 1);
        if (p5 == std::string::npos)
            continue;
        std::string id = line.substr(0, p1);
        if (!validId(id) || isOwnTitle(id))
            continue;
        std::string title = line.substr(p1 + 1, p2 - p1 - 1);
        std::string cat = line.substr(p2 + 1, p3 - p2 - 1);
        bool demo = line.substr(p3 + 1, p4 - p3 - 1) == "1";
        std::string imageRoot = line.substr(p4 + 1, p5 - p4 - 1);
        size_t p6 = line.find('\t', p5 + 1);
        if (p6 == std::string::npos)
            continue;
        int64_t dirMtime = std::strtoll(line.c_str() + p5 + 1, nullptr, 10);
        App app;
        app.id = id;
        app.title = title;
        app.category = cat;
        app.accent = hashstr(id);
        app.demo = demo;
        app.imageRoot = imageRoot;
        app.dirMtime = dirMtime;
        app.version = line.substr(p6 + 1);
        out.insert_or_assign(std::move(id), std::move(app));
    }
    return out;
}

// Сохраняет результаты сканирования для быстрого следующего запуска.
static bool saveAppsCache(const std::string &path, const std::vector<App> &apps) {
    if (path.empty())
        return false;
    std::string temp = path + ".tmp";
    {
        std::ofstream f(temp, std::ios::trunc);
        if (!f)
            return false;
        f << "VER\t4\n";
        for (const auto &a : apps) {
            f << a.id << '\t' << sanitizeField(a.title) << '\t' << sanitizeField(a.category) << '\t'
              << (a.demo ? '1' : '0') << '\t' << sanitizeField(a.imageRoot) << '\t' << a.dirMtime
              << '\t' << sanitizeField(a.version) << '\n';
        }
        f.flush();
        if (!f) {
            f.close();
            std::remove(temp.c_str());
            return false;
        }
    }
    return replaceWithBackup(path, temp);
}

// Добавляет приложение по данным SFO или использует подходящую запись кеша.
static void addAppIncremental(std::vector<App> &result, std::unordered_set<std::string> &found,
                              std::unordered_map<std::string, std::string> &installedVersions,
                              const std::string &root, const std::string &id, bool appmeta,
                              std::unordered_map<std::string, App> &prevCache,
                              bool forceRescan, bool &cacheDirty) {
    if (!validId(id) || found.count(id))
        return;
    // Сам Horizon и Horizon Updater в библиотеке не показываем.
    if (isOwnTitle(id)) {
        found.insert(id);
        auto own = sfo(root + "/" + id + (appmeta ? "/param.sfo" : "/sce_sys/param.sfo"));
        installedVersions[id] = own["APP_VER"];
        return;
    }
    std::string appDir = root + "/" + id;
    std::string expectedImageRoot = appDir + (appmeta ? "/" : "/sce_sys/");
    int64_t currentMtime = readDirMtime(appDir);

    if (!forceRescan && currentMtime > 0) {
        auto it = prevCache.find(id);
        if (it != prevCache.end() && it->second.dirMtime == currentMtime &&
            it->second.imageRoot == expectedImageRoot) {
            found.insert(id);
            installedVersions[id] = it->second.version;
            // ID уже отмечен в found, повторно эта запись кеша не понадобится.
            result.push_back(std::move(it->second));
            return;
        }
    }

    auto meta = sfo(appDir + (appmeta ? "/param.sfo" : "/sce_sys/param.sfo"));
#ifdef __vita__
    if (meta.empty() && !appmeta)
        meta = sfo("ur0:appmeta/" + id + "/param.sfo");
#endif
    if (meta.empty())
        return;
    std::string title = meta["TITLE"];
    if (title.empty())
        title = id;
    std::string cat = meta["CATEGORY"];

    found.insert(id);
    installedVersions[id] = meta["APP_VER"];
    if (cat == "gda")
        return;
    cacheDirty = true;
    App app;
    app.id = id;
    app.title = cleanTitle(title);
    app.category = cat;
    app.accent = hashstr(id);
    app.demo = false;
    app.imageRoot = expectedImageRoot;
    app.dirMtime = currentMtime;
    app.version = storeVersions.effective(id, meta["APP_VER"]);
    result.push_back(std::move(app));
}

// Перебирает установленные приложения в указанном каталоге.
static void scanRootIncremental(std::vector<App> &result, std::unordered_set<std::string> &found,
                                std::unordered_map<std::string, std::string> &installedVersions,
                                const std::string &root, bool appmeta,
                                std::unordered_map<std::string, App> &prevCache,
                                bool forceRescan, bool &cacheDirty) {
#ifdef __vita__
    SceUID dir = sceIoDopen(root.c_str());
    if (dir < 0)
        return;
    SceIoDirent ent{};
    while (sceIoDread(dir, &ent) > 0) {
        addAppIncremental(result, found, installedVersions, root, ent.d_name, appmeta, prevCache,
                          forceRescan, cacheDirty);
        std::memset(&ent, 0, sizeof ent);
    }
    sceIoDclose(dir);
#else
    DIR *dir = opendir(root.c_str());
    if (!dir)
        return;
    while (dirent *ent = readdir(dir)) {
        addAppIncremental(result, found, installedVersions, root, ent->d_name, appmeta, prevCache,
                          forceRescan, cacheDirty);
    }
    closedir(dir);
#endif
}

#ifdef __vita__
static bool endsWithVpk(const std::string &name) {
    if (name.size() < 4)
        return false;
    std::string ext = name.substr(name.size() - 4);
    for (char &c : ext)
        if (c >= 'A' && c <= 'Z')
            c += 32;
    return ext == ".vpk";
}

// Ищет пакеты VPK в существующем каталоге.
static void scanVpkRoot(const std::string &root, std::vector<App> &result,
                        const std::unordered_map<std::string, std::string> &installedVersions,
                        std::set<std::string> &seenPackages) {
    SceUID dir = sceIoDopen(root.c_str());
    if (dir < 0)
        return;
    SceIoDirent ent{};
    while (sceIoDread(dir, &ent) > 0) {
        std::string name = ent.d_name;
        if (!endsWithVpk(name)) {
            std::memset(&ent, 0, sizeof ent);
            continue;
        }
        std::string path = root + "/" + name;
        std::vector<uint8_t> sfoData;
        if (!zipReadEntry(path, "sce_sys/param.sfo", sfoData) &&
            !zipReadEntry(path, "param.sfo", sfoData)) {
            std::memset(&ent, 0, sizeof ent);
            continue;
        }
        auto meta = parseSfo(sfoData);
        std::string titleId = meta["TITLE_ID"], packageVersion = meta["APP_VER"];
        // Собственный VPK Horizon не показываем как пакет для установки.
        if (isOwnTitle(titleId)) {
            std::memset(&ent, 0, sizeof ent);
            continue;
        }
        auto installed = installedVersions.find(titleId);
        if (validId(titleId) && installed != installedVersions.end() && !packageVersion.empty() &&
            (packageVersion == installed->second ||
             packageVersion == storeVersions.packageVersionOf(titleId))) {
            std::memset(&ent, 0, sizeof ent);
            continue;
        }
        if (!titleId.empty() && seenPackages.count(titleId)) {
            std::memset(&ent, 0, sizeof ent);
            continue;
        }
        if (!titleId.empty())
            seenPackages.insert(titleId);
        else
            seenPackages.insert(path);
        App app;
        app.id = vpkSyntheticId(path + std::to_string(readDirMtime(path)));
        app.title = cleanTitle(meta["TITLE"]);
        if (app.title.empty()) {
            app.title = name.substr(0, name.size() - 4);
            app.title = cleanTitle(app.title);
        }
        if (app.title.empty())
            app.title = name.substr(0, name.size() - 4);
        app.category = meta["CATEGORY"];
        app.accent = hashstr(path);
        app.isVpk = true;
        app.packagePath = path;
        app.packageTitleId = validId(titleId) ? titleId : "";
        app.packageVersion = packageVersion;
        app.description.clear();
        setVpkFallbackDescription(app);
        result.push_back(std::move(app));
        std::memset(&ent, 0, sizeof ent);
    }
    sceIoDclose(dir);
}
#endif

#ifdef __vita__
// Журналы нужны только для разбора сбоев, обычно их нет. Включает пустой файл, общий с плагинами.
static bool loggingEnabled() {
    static const bool enabled = [] {
        SceIoStat stat;
        return sceIoGetstat("ux0:data/Horizon/log.enable", &stat) >= 0;
    }();
    return enabled;
}
#endif

// Записывает отметки этапов запуска для диагностики задержек.
static void traceAppTransition(const char *stage, const char *detail = "") {
#ifdef __vita__
    if (!loggingEnabled())
        return;
    FILE *file = std::fopen(HORIZON_DATA_DIR "/launch.log", "a");
    if (!file)
        return;
    std::fprintf(file, "%lld %s %s\n", (long long)time(nullptr), stage, detail);
    std::fclose(file);
#else
    (void)stage;
    (void)detail;
#endif
}

#ifdef __vita__
 #ifndef HORIZON_GXM
static GLboolean blankSplash(const vglSplashDetails *details) {
    return details->must_stop;
}
#endif

struct StartupTrace {
    SceUID fd = -1;
    SceInt64 startedUs = 0;
    volatile int writeLock = 0;
    // Вокруг сна карта может быть недоступна, и запись способна подвесить приставку:
    // строки тогда копим в памяти. 0: пишем сразу, -1: сон, иначе время, с которого можно писать.
    static constexpr SceInt64 afterSleepUs = 5000000;
    SceInt64 writeFrom = 0;
    std::string held;

    void hold() {
        lock();
        writeFrom = -1;
        __sync_lock_release(&writeLock);
    }
    void release(bool slept) {
        lock();
        if (writeFrom)
            writeFrom = slept ? sceKernelGetSystemTimeWide() + afterSleepUs : 1;
        __sync_lock_release(&writeLock);
    }
    void lock() {
        while (__sync_lock_test_and_set(&writeLock, 1))
            sceKernelDelayThread(1000);
    }

    void begin() {
        startedUs = sceKernelGetSystemTimeWide();
        sceIoMkdir(HORIZON_DATA_DIR "", 0777);
        sceIoRemove(HORIZON_DATA_DIR "/startup_prev.log");
        if (!loggingEnabled()) {
            // Остались от прежних версий.
            sceIoRemove(HORIZON_DATA_DIR "/startup.log");
            sceIoRemove(HORIZON_DATA_DIR "/launch.log");
            sceIoRemove("ux0:data/Horizon/updater.log");
            return;
        }
        // Прошлый лог нужен, чтобы разобрать зависание после перезапуска.
        sceIoRename(HORIZON_DATA_DIR "/startup.log", HORIZON_DATA_DIR "/startup_prev.log");
        fd = sceIoOpen(HORIZON_DATA_DIR "/startup.log", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC,
                       0777);
        mark("process.begin");
    }

    void mark(const char *stage, const char *detail = nullptr) {
        perfTrace.mark(stage);
        if (fd < 0 || !stage)
            return;
        lock();
        SceInt64 now = sceKernelGetSystemTimeWide();
        double elapsedMs = now >= startedUs ? (double)(now - startedUs) / 1000.0 : 0.0;
        char line[256];
        int length = std::snprintf(line, sizeof(line), "%9.3f ms  %s%s%s\n", elapsedMs, stage,
                                   detail ? "  " : "", detail ? detail : "");
        length = std::min<int>(length, sizeof(line) - 1);
        if (length > 0 && writeFrom && (writeFrom < 0 || now < writeFrom)) {
            if (held.size() < 8192)
                held.append(line, (size_t)length);
        } else if (length > 0) {
            writeFrom = 0;
            if (!held.empty())
                sceIoWrite(fd, held.data(), (SceSize)held.size());
            held.clear();
            sceIoWrite(fd, line, (SceSize)length);
        }
        __sync_lock_release(&writeLock);
    }

    void close() {
        if (fd >= 0) {
            sceIoClose(fd);
            fd = -1;
        }
    }
};
static StartupTrace *startupTrace = nullptr;
#else
struct StartupTrace {
    void begin() {
    }
    void hold() {}
    void release(bool) {}
    void mark(const char *stage, const char * = nullptr) {
        perfTrace.mark(stage);
    }
    void close() {
    }
};
static StartupTrace *startupTrace = nullptr;
#endif
static void startupMark(const char *stage, const char *detail) {
    if (startupTrace)
        startupTrace->mark(stage, detail);
}

#ifdef __vita__
struct VitaNetworkBootstrap {
    SDL_mutex *mutex = nullptr;
    SDL_Thread *thread = nullptr;
    void *memory = nullptr;
    bool finished = false;
    bool netOwned = false;
    bool netCtlOwned = false;
    bool httpModOwned = false;

    static int run(void *data) {
        auto *self = (VitaNetworkBootstrap *)data;
        if (startupTrace)
            startupTrace->mark("network.init.begin");
        sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
        bool httpModOwned = sceSysmoduleLoadModule(SCE_SYSMODULE_HTTP) >= 0;
        static constexpr size_t netMemSize = 256 * 1024;
        void *memory = memalign(64, netMemSize);
        bool netOwned = false;
        bool netCtlOwned = false;
        if (memory) {
            SceNetInitParam params{memory, (int)netMemSize, 0};
            netOwned = sceNetInit(&params) >= 0;
            if (netOwned)
                netCtlOwned = sceNetCtlInit() >= 0;
        }
        SDL_LockMutex(self->mutex);
        self->memory = memory;
        self->netOwned = netOwned;
        self->netCtlOwned = netCtlOwned;
        self->httpModOwned = httpModOwned;
        self->finished = true;
        SDL_UnlockMutex(self->mutex);
        if (startupTrace)
            startupTrace->mark("network.init.ready", netOwned && netCtlOwned
                                                         ? "net+netctl ready"
                                                         : "network init failed/partial");
        SDL_Event ev{};
        ev.type = SDL_USEREVENT;
        SDL_PushEvent(&ev);
        return 0;
    }

    bool start() {
        mutex = SDL_CreateMutex();
        if (!mutex)
            return false;
        thread = SDL_CreateThread(run, "vita-network-init", this);
        return thread != nullptr;
    }

    bool isFinished() {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        bool result = finished;
        SDL_UnlockMutex(mutex);
        return result;
    }

    void close() {
        if (thread)
            SDL_WaitThread(thread, nullptr);
        if (netCtlOwned)
            sceNetCtlTerm();
        if (netOwned)
            sceNetTerm();
        if (httpModOwned)
            sceSysmoduleUnloadModule(SCE_SYSMODULE_HTTP);
        if (netOwned)
            sceSysmoduleUnloadModule(SCE_SYSMODULE_NET);
        std::free(memory);
        if (mutex)
            SDL_DestroyMutex(mutex);
    }
};
#endif

// Индекс ускоряет проверку статуса установки карточек магазина.
static std::unordered_set<std::string> buildInstalledIds(const std::vector<App> &apps) {
    std::unordered_set<std::string> ids;
    ids.reserve(apps.size());
    for (const auto &app : apps)
        ids.insert(app.id);
    return ids;
}

// Строго упорядоченный список уже готов. При одинаковых названиях сохраняем
// прежний вызов sort, чтобы не менять поведение для таких записей.
static void sortAppsByTitle(std::vector<App> &apps) {
    auto lessTitle = [](const App &a, const App &b) { return a.title < b.title; };
    if (std::adjacent_find(apps.begin(), apps.end(),
                           [&](const App &a, const App &b) { return !lessTitle(a, b); }) ==
        apps.end())
        return;
    std::sort(apps.begin(), apps.end(), lessTitle);
}

// Собирает библиотеку установленных приложений и локальных пакетов.
static std::vector<App> scan(const std::string &library, const std::string &cachePath = "",
                             bool forceRescan = false) {
    PerformanceScope perfScope("library.scan");
    auto prevCache =
        (!cachePath.empty()) ? loadAppsCacheMap(cachePath) : std::unordered_map<std::string, App>{};
    bool cacheDirty = forceRescan || prevCache.empty();

    std::vector<App> result;
    std::unordered_set<std::string> found;
    std::unordered_map<std::string, std::string> installedVersions;
    result.reserve(prevCache.size());
    found.reserve(prevCache.size());
    installedVersions.reserve(prevCache.size());
    if (!library.empty()) {
        scanRootIncremental(result, found, installedVersions, library, false, prevCache,
                            forceRescan, cacheDirty);
    }
#ifdef __vita__
    else {
        scanRootIncremental(result, found, installedVersions, "ux0:app", false, prevCache,
                            forceRescan, cacheDirty);
        scanRootIncremental(result, found, installedVersions, "ur0:app", false, prevCache,
                            forceRescan, cacheDirty);
        scanRootIncremental(result, found, installedVersions, "vs0:app", false, prevCache,
                            forceRescan, cacheDirty);
        scanRootIncremental(result, found, installedVersions, "ur0:appmeta", true, prevCache,
                            forceRescan, cacheDirty);
        scanRootIncremental(result, found, installedVersions, "gro0:app", false, prevCache,
                            forceRescan, cacheDirty);
    }
#else
    else {
        const char *names[] = {"Shelter",  "Horizon",    "Journey", "Arcade",
                               "Explorer", "Dreamscape", "Ocean",   "Gallery"};
        for (int i = 0; i < 8; i++) {
            std::string id = "DEMO0000" + std::to_string(i + 1);
            App app;
            app.id = id;
            app.title = names[i];
            app.category = i == 6 ? "utility" : "gd";
            app.accent = hashstr(id);
            app.demo = true;
            result.push_back(std::move(app));
        }
    }
#endif

    if (result.size() != prevCache.size())
        cacheDirty = true;
    sortAppsByTitle(result);
    if (!cachePath.empty() && cacheDirty) {
        saveAppsCache(cachePath, result);
    }
#ifdef __vita__
    std::set<std::string> seenPackages;
    scanVpkRoot("ux0:vpk", result, installedVersions, seenPackages);
    scanVpkRoot("ux0:data/psvitaalive/downloads", result, installedVersions, seenPackages);
#endif
    return result;
}

// Удаляет устаревшие файлы кеша обложек.
static void cleanupCoverCache(const std::vector<App> &apps) {
#ifdef __vita__
    const char *dirPath = HORIZON_DATA_DIR "/covers";
    std::set<std::string> validFiles;
    for (const auto &a : apps) {
        if (!a.demo && a.id != storeId) {
            validFiles.insert(a.id + ".raw");
        }
    }

    SceUID dir = sceIoDopen(dirPath);
    if (dir < 0)
        return;
    SceIoDirent ent{};
    std::vector<std::string> toDelete;
    while (sceIoDread(dir, &ent) > 0) {
        std::string name = ent.d_name;
        if (name == "." || name == "..") {
            std::memset(&ent, 0, sizeof ent);
            continue;
        }
        bool isRaw = name.size() > 4 && name.compare(name.size() - 4, 4, ".raw") == 0;
        bool isLegacyOrTemp = (name.size() > 4 && name.compare(name.size() - 4, 4, ".bmp") == 0) ||
                              (name.size() > 4 && name.compare(name.size() - 4, 4, ".tmp") == 0) ||
                              (name.size() > 4 && name.compare(name.size() - 4, 4, ".bak") == 0);

        if (isLegacyOrTemp || (isRaw && !validFiles.count(name))) {
            toDelete.push_back(std::string(dirPath) + "/" + name);
        }
        std::memset(&ent, 0, sizeof ent);
    }
    sceIoDclose(dir);

    for (const auto &path : toDelete) {
        sceIoRemove(path.c_str());
    }
#else
    (void)apps;
#endif
}

#ifndef __vita__
static int clearLocalCoverCache() {
    DIR *dir = opendir("assets/covers");
    if (!dir)
        return 0;
    int removed = 0;
    while (dirent *ent = readdir(dir)) {
        std::string name = ent->d_name;
        if (name.size() > 4 && name.compare(name.size() - 4, 4, ".raw") == 0) {
            std::string path = "assets/covers/" + name;
            if (std::remove(path.c_str()) == 0)
                removed++;
        }
    }
    closedir(dir);
    return removed;
}
#endif

// Компактный кеш хранит только записи установленных приложений, включая промахи.
// Оба языка сохраняются вместе, поэтому смена языка не требует чтения большого каталога.
using PsvitaAliveRows = std::unordered_map<std::string, std::array<std::string, 5>>;
static std::string psvitaAliveKey(const App &app) {
    const char *platform = "HB";
    switch (appCategory(app)) {
    case 2: platform = "VITA"; break;
    case 3: platform = "PSP"; break;
    case 4: platform = "PSONE"; break;
    }
    return metadataId(app) + "\t" + platform;
}
static std::string psvitaAliveCachePath() {
#ifdef __vita__
    return HORIZON_DATA_DIR "/psvitaalive_cache.tsv";
#else
    return "psvitaalive_cache.tsv";
#endif
}
static std::string psvitaAliveStamp(const std::string &path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f)
        return {};
    return std::to_string(readDirMtime(path)) + "\t" + std::to_string((long long)f.tellg());
}
struct PsvitaAliveCache {
    std::mutex mutex;
    bool initialized = false;
    std::string stamp;
    PsvitaAliveRows rows;
};
static PsvitaAliveCache &psvitaAliveCache() {
    static PsvitaAliveCache cache;
    return cache;
}
// Вызывается под mutex. Проверяет версию формата и состояние исходного каталога.
static void loadPsvitaAliveCache(PsvitaAliveCache &cache, const std::string &source) {
    if (cache.initialized)
        return;
    cache.initialized = true;
    cache.stamp = psvitaAliveStamp(source);
    std::ifstream f(psvitaAliveCachePath());
    std::string line;
    if (cache.stamp.empty() || !std::getline(f, line) || line != "PSVA1\t" + cache.stamp)
        return;
    while (std::getline(f, line)) {
        std::istringstream row(line);
        std::string id, platform;
        std::getline(row, id, '\t');
        std::getline(row, platform, '\t');
        if (!validId(id) || platform.empty())
            continue;
        std::array<std::string, 5> values{};
        for (auto &value : values)
            std::getline(row, value, '\t');
        cache.rows[id + "\t" + platform] = std::move(values);
    }
}
static bool psvitaAliveNeedsRefresh(const std::vector<App> &apps, const std::string &source) {
    auto &cache = psvitaAliveCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    loadPsvitaAliveCache(cache, source);
    if (cache.stamp.empty())
        return false;
    for (const auto &app : apps)
        if (app.id != storeId && !cache.rows.count(psvitaAliveKey(app)))
            return true;
    return false;
}
// Читает исходный каталог и сохраняет только нужные строки. Выполняется рабочим потоком.
static void rebuildPsvitaAliveCache(const std::vector<std::string> &keys, const std::string &source) {
    std::string stamp = psvitaAliveStamp(source);
    if (stamp.empty())
        return;
    PsvitaAliveRows rows;
    for (const auto &key : keys)
        rows[key] = {};
    std::ifstream f(source);
    std::string line;
    while (std::getline(f, line)) {
        std::array<std::string, 7> fields{};
        std::istringstream row(line);
        for (auto &field : fields)
            std::getline(row, field, '\t');
        auto it = rows.find(fields[0] + "\t" + fields[1]);
        if (it != rows.end())
            it->second = {fields[2], fields[3], fields[4], fields[5], fields[6]};
    }
    if (f.bad() || psvitaAliveStamp(source) != stamp)
        return;
    std::string path = psvitaAliveCachePath(), temp = path + ".tmp";
    {
        std::ofstream out(temp, std::ios::trunc);
        out << "PSVA1\t" << stamp << '\n';
        for (const auto &entry : rows) {
            out << entry.first;
            for (const auto &value : entry.second)
                out << '\t' << sanitizeField(value);
            out << '\n';
        }
        out.close();
        if (!out || !replaceWithBackup(path, temp))
            std::remove(temp.c_str());
    }
    auto &cache = psvitaAliveCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    cache.stamp = stamp;
    cache.rows = std::move(rows);
    cache.initialized = true;
}
static void applyPsvitaAliveCatalog(std::vector<App> &apps, const std::string &source,
                                   bool sortAfter = true) {
    auto &cache = psvitaAliveCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    loadPsvitaAliveCache(cache, source);
    bool changed = false;
    for (App &app : apps) {
        if (app.id == storeId)
            continue;
        auto it = cache.rows.find(psvitaAliveKey(app));
        if (it == cache.rows.end())
            continue;
        const auto &row = it->second;
        if (!row[0].empty()) {
            app.title = cleanTitle(row[0]);
            app.localTitle = true;
            changed = true;
        }
        const std::string &desc = russianUi ? row[2] : row[1];
        const std::string &fallback = russianUi ? row[1] : row[2];
        const std::string &selected = !desc.empty() ? desc : fallback;
        if (!selected.empty()) {
            app.description = selected;
            if (!app.isVpk)
                app.localDescription = true;
            changed = true;
        }
        // row[4] не применяем: версия в поставляемом каталоге устаревает, ее сообщает сервер.
        app.wrappedDescReady = false;
    }
    if (changed && sortAfter)
        sortAppsByTitle(apps);
}

// Добавляет встроенную карточку Horizon Store и задает ее подпись.
static void customizeStore(std::vector<App> &apps) {
    auto it =
        std::find_if(apps.begin(), apps.end(), [](const App &app) { return app.id == storeId; });
    if (it == apps.end()) {
        App app;
        app.id = storeId;
        app.category = "mg";
        app.accent = hashstr(storeId);
        app.demo = true;
        apps.push_back(std::move(app));
        it = std::prev(apps.end());
    }
    it->title = "Horizon Store";
    it->description =
        russianUi ? "Каталог Homebrew приложений для PS Vita" : "Homebrew app catalog for PS Vita";
    it->localTitle = true;
    it->localDescription = true;
    it->wrappedDescReady = false;
}
static bool pinnedStoreId(const App &app, int) {
    return app.id == storeId;
}
// Закрепляет магазин в начале видимого списка.
static void pinStore(std::vector<int> &visible, const std::vector<App> &apps, int category) {
    auto it = std::find_if(visible.begin(), visible.end(),
                           [&](int index) { return pinnedStoreId(apps[index], category); });
    if (it != visible.end())
        std::rotate(visible.begin(), it, it + 1);
}
// Размещает доступные для установки пакеты в начале списка.
static void pinVpk(std::vector<int> &visible, const std::vector<App> &apps, int category) {
    auto first = visible.begin();
    if (first != visible.end() && pinnedStoreId(apps[*first], category))
        ++first;
    // Размещаем локальные VPK сразу после закреплённой карточки магазина.
    std::stable_partition(first, visible.end(), [&](int index) { return apps[index].isVpk; });
}
// Выбирает начальную карточку с учетом закрепленных элементов.
static int initialSelection(const std::vector<int> &visible, const std::vector<App> &apps,
                            int category) {
    return visible.size() > 1 && pinnedStoreId(apps[visible[0]], category) ? 1 : 0;
}
// Вычисляет положение полосы карточек для выбранного элемента.
static float scrollTarget(const std::vector<int> &visible, const std::vector<App> &apps,
                          int category, int selected) {
    bool pinned = !visible.empty() && pinnedStoreId(apps[visible[0]], category);
    return (float)(std::max(0, selected - (pinned ? 0 : 1)) * cardStep);
}

// Выполняет сканирование библиотеки в фоне и передает готовый список интерфейсу.
struct LibraryLoader {
    SDL_mutex *mutex = nullptr;
    SDL_cond *cond = nullptr;
    SDL_Thread *thread = nullptr;
    bool stop = false;
    bool hasJob = false;
    bool working = false;
    bool ready = false;
    std::string library, cachePath;
    bool forceRescan = false;
    bool packagesOnly = false;
    std::vector<App> packageBase;
    std::vector<App> result;

    // Сканирует библиотеку в рабочем потоке, чтобы не задерживать обработку ввода.
    static int run(void *data) {
        auto *self = (LibraryLoader *)data;
        for (;;) {
            SDL_LockMutex(self->mutex);
            while (!self->stop && !self->hasJob)
                SDL_CondWait(self->cond, self->mutex);
            if (self->stop) {
                SDL_UnlockMutex(self->mutex);
                break;
            }
            self->working = true;
            self->hasJob = false;
            std::string lib = self->library;
            std::string cache = self->cachePath;
            bool force = self->forceRescan;
            bool scanPackages = self->packagesOnly;
            std::vector<App> base;
            if (scanPackages)
                base = std::move(self->packageBase);
            SDL_UnlockMutex(self->mutex);

            startupMark("library.scan.begin", force ? "forced" : "initial");
            std::vector<App> scanned;
            if (scanPackages) {
#ifdef __vita__
                // Сохраняем установленные приложения и перечитываем только два каталога VPK.
                std::unordered_map<std::string, std::string> installed;
                for (const auto &app : base)
                    if (!app.isVpk && validId(app.id))
                        installed[app.id] = app.version;
                base.erase(std::remove_if(base.begin(), base.end(),
                                          [](const App &app) { return app.isVpk; }),
                           base.end());
                std::set<std::string> seen;
                scanVpkRoot("ux0:vpk", scanned, installed, seen);
                scanVpkRoot("ux0:data/psvitaalive/downloads", scanned, installed, seen);
                base.insert(base.end(), std::make_move_iterator(scanned.begin()),
                            std::make_move_iterator(scanned.end()));
                scanned = std::move(base);
                sortAppsByTitle(scanned);
#else
                scanned = std::move(base);
#endif
            } else {
                scanned = scan(lib, cache, force);
                customizeStore(scanned);
            }
            {
                char detail[64];
                std::snprintf(detail, sizeof(detail), "apps=%u forced=%d", (unsigned)scanned.size(),
                              force ? 1 : 0);
                startupMark("library.scan.done", detail);
            }

            SDL_LockMutex(self->mutex);
            self->working = false;
            if (!self->stop) {
                self->result = std::move(scanned);
                self->ready = true;
            }
            SDL_UnlockMutex(self->mutex);

            SDL_Event ev{};
            ev.type = SDL_USEREVENT;
            SDL_PushEvent(&ev);
        }
        return 0;
    }

    bool start() {
        mutex = SDL_CreateMutex();
        cond = SDL_CreateCond();
        if (!mutex || !cond)
            return false;
        thread = SDL_CreateThread(run, "library-loader", this);
        return thread != nullptr;
    }

    void request(const std::string &lib, const std::string &cache, bool force) {
        if (!thread)
            return;
        SDL_LockMutex(mutex);
        library = lib;
        cachePath = cache;
        forceRescan = force;
        packagesOnly = false;
        hasJob = true;
        ready = false;
        SDL_CondSignal(cond);
        SDL_UnlockMutex(mutex);
    }

    // Запрашивает обновление карточек VPK после FTP без полного сканирования библиотеки.
    bool requestPackages(const std::vector<App> &apps) {
        if (!thread)
            return false;
        SDL_LockMutex(mutex);
        if (working || hasJob || ready) {
            SDL_UnlockMutex(mutex);
            return false;
        }
        packageBase = apps;
        packagesOnly = true;
        forceRescan = false;
        hasJob = true;
        SDL_CondSignal(cond);
        SDL_UnlockMutex(mutex);
        return true;
    }

    bool isBusy() {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        bool b = working || hasJob;
        SDL_UnlockMutex(mutex);
        return b;
    }

    bool take(std::vector<App> &out) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        if (!ready) {
            SDL_UnlockMutex(mutex);
            return false;
        }
        out = std::move(result);
        ready = false;
        SDL_UnlockMutex(mutex);
        return true;
    }

    void close() {
        if (thread) {
            SDL_LockMutex(mutex);
            stop = true;
            SDL_CondSignal(cond);
            SDL_UnlockMutex(mutex);
            SDL_WaitThread(thread, nullptr);
        }
        if (cond)
            SDL_DestroyCond(cond);
        if (mutex)
            SDL_DestroyMutex(mutex);
    }
};
