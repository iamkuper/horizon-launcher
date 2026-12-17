// Проверки распаковки и очереди обновлений. Запуск: python3 tests/install_queue.py
#define main horizonOriginalMain
#include "../src/main.cpp"
#undef main

static int failures = 0;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::printf("FAIL line %d: %s\n", __LINE__, #x);                                       \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)

static std::string slurp(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
static void copyFile(const std::string &from, const std::string &to) {
    std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing);
}
static App app(const std::string &id, const std::string &latest) {
    App a;
    a.id = a.title = id;
    a.version = "1.0";
    a.latestVersion = latest;
    a.latestVpkUrl = "https://example.invalid/" + id + "-" + latest;
    return a;
}
template <class F> static bool waitFor(F ready) {
    for (int i = 0; i < 300; ++i, SDL_Delay(10))
        if (ready())
            return true;
    return false;
}
static std::atomic<int> downloads{0};
static std::atomic<bool> installOk{true};
static std::string installedContent;
static std::string gameArchive = "good.zip";
static std::atomic<int> installs{0};

// DEAD00001 всегда недоступен, остальные скачиваются сразу.
static int fakeDownload(const UpdateJob &job, const std::string &path, UpdateService *self) {
    ++downloads;
    UpdateService::setProgress(self, {job.id, job.title, 0, 0, 1, false});
    if (job.id == "DEAD00001")
        return -2;
    // Долгая загрузка: пишет часть файла и ждет паузы или отмены.
    if (job.title.find("SLOW") == 0) {
        std::ofstream(path) << "partial";
        SDL_LockMutex(self->mutex);
        self->downloadActive = true;
        SDL_UnlockMutex(self->mutex);
        while (!self->manualPauseRequested && !self->pauseRequested &&
               !(job.automatic && self->automaticHeld))
            SDL_Delay(1);
        SDL_LockMutex(self->mutex);
        self->downloadActive = false;
        SDL_UnlockMutex(self->mutex);
        if (!self->manualPauseRequested && !self->pauseRequested)
            return -2;
        return -1;
    }
    copyFile(job.stage ? gameArchive : "good.zip", path);
    return 1;
}
static bool fakeInstall(const UpdateJob &job, const std::string &folder) {
    ++installs;
    installedContent = job.version + ":" + slurp(folder + "/eboot.bin");
    return installOk;
}
static void reset() {
    std::filesystem::remove_all("build");
    std::filesystem::create_directories(UpdateService::root());
    downloads = 0;
    installOk = true;
}
static std::vector<std::pair<std::string, bool>> finish(UpdateService &s) {
    std::vector<std::pair<std::string, bool>> done;
    CHECK(waitFor([&] { return s.takeCompleted(done); }));
    return done;
}

static void testArchives() {
    CHECK(zipExtractAll("nested.zip", "nested"));
    CHECK(slurp("nested/eboot.bin") == "root" && slurp("nested/data/eboot.bin") == "nested");
    std::vector<uint8_t> bytes;
    CHECK(zipReadEntry("nested.zip", "eboot.bin", bytes) &&
          std::string(bytes.begin(), bytes.end()) == "root");
    CHECK(!zipReadEntry("nested.zip", "boot.bin", bytes));
    CHECK(!zipExtractAll("corrupt.zip", "corrupt"));
    CHECK(!zipReadEntry("corrupt.zip", "eboot.bin", bytes));
    CHECK(!zipExtractAll("escape.zip", "escape"));
    CHECK(zipExtractAll("zip64.zip", "zip64"));
    CHECK(slurp("zip64/a.bin").size() == 300000 && slurp("zip64/dir/b.bin") == "second");
    CHECK(zipReadEntry("huge.zip", "last.bin", bytes) &&
          std::string(bytes.begin(), bytes.end()) == "beyond");
    for (int i = 0; i < 400; ++i)
        if (!zipExtractAll("zero" + std::to_string(i) + ".zip", "zero")) {
            CHECK(!"valid compressible archive rejected");
            break;
        }
}
static void testFailedInstallIsDownloadedAgain() {
    reset();
    UpdateService s;
    CHECK(s.start());
    App a = app("GAME00001", "1.1");
    installOk = false;
    CHECK(s.enqueue(a));
    auto done = finish(s);
    CHECK(done.size() == 1 && !done[0].second);
    CHECK(!s.hasDownloadedUpdate(a) && s.hasFailedUpdate(a));
    CHECK(!s.hasFailedUpdate(app("GAME00001", "1.2")));
    installOk = true;
    CHECK(s.enqueue(a));
    done = finish(s);
    CHECK(done.size() == 1 && done[0].second && downloads == 2);
    CHECK(s.takeInstalledVersion(a.id) == "1.1");
    s.close();
}
static void testVersionsAreNotMixed() {
    reset();
    UpdateService s;
    CHECK(s.start());
    App old = app("GAME00001", "1.1"), fresh = app("GAME00001", "1.2");
    copyFile("good.zip", UpdateService::root() + "/GAME00001.vpk");
    CHECK(s.enqueue(old, false));
    CHECK(waitFor([&] { return s.hasDownloadedUpdate(old) && !s.busy(); }));
    CHECK(!std::filesystem::exists(UpdateService::root() + "/GAME00001.vpk"));
    CHECK(!s.hasDownloadedUpdate(fresh));
    CHECK(s.enqueue(fresh));
    auto done = finish(s);
    CHECK(done.size() == 1 && done[0].second && downloads == 2);
    CHECK(installedContent == "1.2:root" && s.takeInstalledVersion(fresh.id) == "1.2");
    CHECK(!s.hasDownloadedUpdate(old));
    // Скачанный выпуск ставится без повторной загрузки.
    CHECK(s.enqueue(fresh, false));
    CHECK(waitFor([&] { return s.hasDownloadedUpdate(fresh) && !s.busy(); }));
    CHECK(s.enqueue(fresh));
    CHECK(finish(s)[0].second && downloads == 3);
    s.close();
}
static void testDeadServerDoesNotBlockQueue() {
    reset();
    UpdateService s;
    CHECK(s.start());
    App dead = app("DEAD00001", "2.0");
    CHECK(s.enqueue(dead) && s.enqueue(app("GAME00002", "2.0")));
    auto done = finish(s);
    CHECK(done.size() == 1 && done[0].first == "GAME00002" && done[0].second);
    CHECK(s.isQueued(dead.id));
    // Во время ожидания повтора ручная пауза должна срабатывать.
    CHECK(s.pauseDownload(dead.id) && s.isManuallyPaused(dead.id) && !s.busy());
    CHECK(s.resumeDownload(dead.id));
    CHECK(waitFor([&] { return downloads >= 3 && s.isQueued(dead.id); }));
    // Пропускаем ожидание: после серии сбоев задание уходит на паузу.
    CHECK(waitFor([&] {
        SDL_LockMutex(s.mutex);
        for (auto &job : s.queue)
            job.retryAt = 0;
        SDL_CondBroadcast(s.cond);
        SDL_UnlockMutex(s.mutex);
        return s.isManuallyPaused(dead.id);
    }));
    CHECK(downloads == 2 + UpdateService::maxFailures && !s.busy());
    s.close();
}
static void testQueueSurvivesLaunch() {
    reset();
    {
        UpdateService s;
        CHECK(s.start());
        s.pauseRequested = true;
        CHECK(s.enqueue(app("GAME00001", "1.1")) && s.enqueue(app("GAME00002", "1.1")));
        StoreRelease r;
        r.id = "SHOP00001";
        r.title = "Shop";
        r.version = "3.0";
        r.downloadUrl = "https://example.invalid/shop";
        CHECK(s.enqueueStore(r));
        CHECK(s.pauseForLaunch());
        s.close();
    }
    CHECK(UpdateService::loadPendingJobs().size() == 3);
    UpdateService s;
    CHECK(s.start());
    // Новая загрузка до восстановления не должна затереть сохраненные.
    s.pauseRequested = true;
    CHECK(s.enqueue(app("GAME00003", "1.1")));
    CHECK(UpdateService::loadPendingJobs().size() == 4);
    s.restorePausedDownload();
    SDL_LockMutex(s.mutex);
    CHECK(s.queue.size() == 4 && s.queue[0].id == "GAME00001" && s.queue[2].storeInstall &&
          s.queue[2].packageId == "SHOP00001");
    SDL_UnlockMutex(s.mutex);
    s.resumeAfterLaunchFailure();
    std::vector<std::pair<std::string, bool>> all, part;
    CHECK(waitFor([&] {
        if (s.takeCompleted(part)) {
            all.insert(all.end(), part.begin(), part.end());
            part.clear();
        }
        return all.size() == 4;
    }));
    for (const auto &result : all)
        CHECK(result.second);
    s.close();
    CHECK(UpdateService::loadPendingJobs().empty());
}

static void testIncompleteGameData() {
    reset();
    installs = 0;
    StoreRelease r;
    r.id = "SHOP00001";
    r.title = "Shop";
    r.version = "3.0";
    r.downloadUrl = "https://example.invalid/shop";
    r.gameFilesUrl = "https://example.invalid/data";
    r.gameFilesPath = "ux0:data/shop";
    const std::string target = r.gameFilesPath;
    std::filesystem::remove_all("ux0:data");
    // Файл на месте каталога имитирует ошибку записи.
    std::filesystem::create_directories("ux0:data");
    { std::ofstream(target) << "x"; }
    UpdateJob job;
    {
        UpdateService s;
        CHECK(s.start() && s.enqueueStore(r));
        CHECK(finish(s)[0].second && s.isIncomplete(r.id));
        CHECK(downloads == 2 && installs == 1);
        s.close();
    }
    UpdateService s;
    CHECK(s.start() && s.isIncomplete(r.id));
    std::filesystem::remove(target);
    CHECK(s.enqueueIncomplete(r.id, job) && job.stage == 2);
    CHECK(finish(s)[0].second && !s.isIncomplete(r.id));
    // Повтор только распаковывает: без загрузки и без переустановки.
    CHECK(downloads == 2 && installs == 1 && slurp(target + "/eboot.bin") == "root");
    CHECK(!s.enqueueIncomplete(r.id, job));
    // Поврежденный архив скачивается заново, приложение не переустанавливается.
    gameArchive = "corrupt.zip";
    CHECK(s.enqueueStore(r) && finish(s)[0].second && s.isIncomplete(r.id));
    gameArchive = "good.zip";
    CHECK(s.enqueueIncomplete(r.id, job) && finish(s)[0].second && !s.isIncomplete(r.id));
    CHECK(downloads == 5 && installs == 2);
    s.close();
}
static void testBackupsAreRead() {
    { std::ofstream("times.tsv.bak") << "GAME00001 120\n"; }
    { std::ofstream("names.tsv.bak") << "GAME00001\tMy name\n"; }
    CHECK(readPlayTimes("times.tsv")["GAME00001"] == 120);
    CHECK(readCustomNames("names.tsv")["GAME00001"] == "My name");
}

// Обложки хранятся по индексу приложения, поэтому новые метаданные не должны менять порядок apps.
static void testMetadataKeepsCoverIndices() {
    std::vector<App> apps;
    for (const char *id : {"ZETA00001", "ALPHA0001", "BETA00001"}) {
        App a;
        a.id = a.title = id;
        apps.push_back(a);
    }
    { std::ofstream("alive.tsv") << "ZETA00001\tHB\tZeta\tDescription\t\tPSVitaAlive\t\n"; }
    std::unordered_map<std::string, MetaCacheEntry> meta;
    meta["ALPHA0001"].id = "ALPHA0001";
    meta["ALPHA0001"].description = "New";
    applyPsvitaAliveCatalog(apps, "alive.tsv", false);
    applyMetaCache(apps, meta, false);
    CHECK(apps[1].description == "New");
    CHECK(apps[0].id == "ZETA00001" && apps[1].id == "ALPHA0001" && apps[2].id == "BETA00001");
    // На экране карточки все равно идут по названию.
    std::vector<int> visible = {0, 1, 2};
    sortRecent(visible, apps, {}, 0);
    CHECK((visible == std::vector<int>{1, 2, 0}));
}

static void testSpaceEstimate() {
    reset();
    StoreRelease r;
    r.id = "SHOP00001";
    CHECK(UpdateService::requiredSpace(r, false) == 0);
    r.sizeBytes = 1000;
    r.gameFilesBytes = 5000;
    CHECK(UpdateService::requiredSpace(r, false) == 12000);
    CHECK(UpdateService::requiredSpace(r, true) == 10000);
    const std::string base = UpdateService::root() + "/" + UpdateService::storeJobId(r.id);
    { std::ofstream(base + ".part") << std::string(400, 'x'); }
    CHECK(UpdateService::requiredSpace(r, false) == 11600);
    { std::ofstream(base + ".data.zip") << std::string(5000, 'x'); }
    CHECK(UpdateService::requiredSpace(r, true) == 5000);
    r.sizeBytes = r.gameFilesBytes = UINT64_MAX;
    CHECK(UpdateService::requiredSpace(r, false) > UINT64_MAX / 4);
}
static void testQueueReservesSpace() {
    reset();
    std::vector<StoreRelease> releases(3);
    const char *ids[] = {"SHOP00001", "SHOP00002", "SHOP00003"};
    for (int i = 0; i < 3; ++i) {
        releases[i].id = releases[i].title = ids[i];
        releases[i].version = "1.0";
        releases[i].downloadUrl = "https://example.invalid/shop";
        releases[i].sizeBytes = 1000 * (i + 1);
    }
    UpdateService s;
    CHECK(s.start());
    s.pauseRequested = true;
    CHECK(s.enqueueStore(releases[0]) && s.enqueueStore(releases[1]));
    CHECK(s.enqueue(app("GAME00001", "1.1"))); // Обновление заменяет старые файлы.
    auto queued = s.queuedStoreInstalls();
    CHECK(queued.size() == 2);
    CHECK(UpdateService::reservedSpace(queued, releases, "SHOP00003") == 3000);
    CHECK(UpdateService::reservedSpace(queued, releases, "SHOP00001") == 2000);
    const std::string base = UpdateService::root() + "/" + UpdateService::storeJobId("SHOP00001");
    { std::ofstream(base + ".part") << std::string(400, 'x'); }
    CHECK(UpdateService::reservedSpace(queued, releases, "SHOP00003") == 2600);
    std::remove((base + ".part").c_str());
    s.resumeAfterLaunchFailure();
    CHECK(waitFor([&] { return !s.busy(); }));
    CHECK(s.queuedStoreInstalls().empty());
    s.close();
}
static void testSelfUpdate() {
    reset();
    const std::string url = std::string(selfDownloadPrefix) + "v99.0.0/Horizon.vpk";
    auto json = [](const std::string &link) {
        return "{\"tag_name\": \"v99.0.0\", \"assets\": [{\"browser_download_url\": \"" + link +
               "\"}], \"body\": \"text\"}";
    };
    SelfRelease release, other;
    CHECK(parseSelfRelease(json(url), release) && release.version == "99.0.0" && release.url == url);
    CHECK(selfUpdateAvailable(release));
    CHECK(!parseSelfRelease(json("https://example.invalid/Horizon.vpk"), other));
    CHECK(!parseSelfRelease("{\"message\": \"rate limit\"}", other));
    // Updater в релизе не подменяет сам Horizon, порядок файлов не важен.
    const std::string updater = std::string(selfDownloadPrefix) + "v99.0.0/HorizonUpdater.zip";
    auto asset = [](const std::string &link) { return "{\"browser_download_url\": \"" + link + "\"}"; };
    for (const std::string &files : {asset(updater) + "," + asset(url), asset(url) + "," + asset(updater)}) {
        CHECK(parseSelfRelease("{\"tag_name\": \"v99.0.0\", \"assets\": [" + files + "]}", other));
        CHECK(other.url == url && other.updaterUrl == updater);
    }
    CHECK(release.updaterUrl.empty());
    CHECK(!validUpdaterUrl("https://example.invalid/HorizonUpdater.zip"));
    CHECK(releaseAppVer("0.8.7") == "00.87" && releaseAppVer("0.8.10").empty());
    release.updaterUrl = updater;
    release.checkedAt = 123;
    writeSelfRelease("self.tsv", release);
    other = readSelfRelease("self.tsv");
    CHECK(other.version == release.version && other.url == url && other.checkedAt == 123);
    CHECK(other.updaterUrl == updater);
    other.version = appVersion;
    CHECK(!selfUpdateAvailable(other));
    other.version = "9/../x";
    CHECK(!validSelfRelease(other));

    UpdateService s;
    CHECK(s.start());
    App a = app(selfTitleId, "99.0.0");
    installs = 0;
    // Установка Updater принимает только его собственный пакет.
    CHECK(!installVerifiedPackage("self.zip", "unpacked", updaterTitleId));
    CHECK(installVerifiedPackage("updater.zip", "unpacked", updaterTitleId));
    CHECK(UpdaterSetup::installed());
    SelfRelease old;
    old.version = "0.8.7";
    CHECK(UpdaterSetup::current(old));
    old.version = "0.8.8";
    CHECK(!UpdaterSetup::current(old));
    CHECK(!std::filesystem::exists("unpacked"));
    // Чужой пакет не сохраняем.
    CHECK(s.enqueue(a, false) && !finish(s)[0].second);
    CHECK(!std::filesystem::exists(UpdateService::selfPackagePath("99.0.0")));
    copyFile("self.zip", "good.zip");
    CHECK(s.enqueue(a, false) && finish(s)[0].second);
    CHECK(std::filesystem::exists(UpdateService::selfPackagePath("99.0.0")));
    CHECK(installs == 0);
    s.close();
}

static void testChargingOnly() {
    reset();
    Settings settings;
    changeAutoUpdate(settings, 23, -1);
    CHECK(settings.autoInstallUpdates == autoOnCharge && settings.autoDownloadUpdates == autoOnCharge);
    changeAutoUpdate(settings, 22, -1);
    CHECK(settings.autoDownloadUpdates == autoOn && settings.autoInstallUpdates == autoOnCharge);
    CHECK(saveSettings("mode.txt", settings));
    CHECK(readSettings("mode.txt").autoDownloadUpdates == autoOn &&
          readSettings("mode.txt").autoInstallUpdates == autoOnCharge);
    changeAutoUpdate(settings, 22, -1);
    CHECK(settings.autoDownloadUpdates == autoOff && settings.autoInstallUpdates == autoOff);
    UpdateService s;
    CHECK(s.start());
    App slow = app("SLOW00001", "1.1"), waiting = app("AUTO00001", "1.1"),
        manual = app("USER00001", "1.1"), taken = app("USER00002", "1.1");
    CHECK(s.enqueue(slow, true, true));
    CHECK(waitFor([&] { return s.canCancel(slow.id) && !s.pauseRequested && s.downloadActive; }));
    CHECK(s.enqueue(waiting, true, true) && s.enqueue(taken, true, true) && s.enqueue(manual));
    // Обновление, запрошенное вручную, зарядки не ждет.
    CHECK(s.enqueue(taken));
    s.holdAutomatic(true, true);
    std::vector<std::pair<std::string, bool>> results, part;
    CHECK(waitFor([&] {
        if (s.takeCompleted(part))
            results.insert(results.end(), part.begin(), part.end());
        return results.size() == 2 && !s.busy();
    }));
    for (const auto &result : results)
        CHECK(result.second && result.first.rfind("USER", 0) == 0);
    // Скачанная часть сохраняется, после подключения задание можно поставить снова.
    CHECK(UpdateService::fileSize(UpdateService::updateBase(slow.id, "1.1") + ".part") > 0);
    CHECK(!s.hasFailedUpdate(slow) && UpdateService::loadPendingJobs().empty());
    // Скачивать можно всегда, а установка ждет зарядки.
    s.holdAutomatic(false, true);
    installs = 0;
    CHECK(s.enqueue(waiting, true, true) && waitFor([&] { return !s.busy(); }));
    CHECK(installs == 0 && s.hasDownloadedUpdate(waiting));
    s.holdAutomatic(false, false);
    CHECK(s.enqueue(waiting, true, true) && finish(s)[0].second && installs == 1);
    s.close();
    UpdateJob job;
    UpdateJob source{"AUTO00001", "t", "https://x/y", "1", "AUTO00001"};
    source.automatic = true;
    CHECK(UpdateService::parseJob(UpdateService::jobRow(source).substr(0, UpdateService::jobRow(source).size() - 1), job) && job.automatic);
}

static void testUninstallRules() {
    reset();
    App a = app("GAME00001", "1.1");
    a.imageRoot = "ux0:app/GAME00001/sce_sys/";
    CHECK(canUninstall(a));
    for (const char *id : {"NPXS10000", "VLCH00001", "HZNUPDT01", "HZNSTR001", "bad"}) {
        App other = a;
        other.id = id;
        CHECK(!canUninstall(other));
    }
    App package = a;
    package.isVpk = true;
    CHECK(!canUninstall(package));
    // Остатки удаленного приложения не затрагивают чужие загрузки.
    UpdateService s;
    CHECK(s.start());
    App b = app("GAME00002", "1.1");
    CHECK(s.enqueue(a, false) && s.enqueue(b, false));
    CHECK(waitFor([&] { return s.hasDownloadedUpdate(a) && s.hasDownloadedUpdate(b) && !s.busy(); }));
    s.forget(a.id);
    CHECK(!s.hasDownloadedUpdate(a) && s.hasDownloadedUpdate(b));
    // Обновление на паузе, невосстановленное обновление и докачка данных не должны вернуть приложение.
    UpdateJob paused{a.id, a.title, "https://example.invalid/a", "1.1", a.id};
    UpdateJob waiting = paused;
    UpdateJob data{UpdateService::storeJobId(a.id), a.title, "https://example.invalid/a", "1.0", a.id};
    data.storeInstall = true;
    data.stage = 2;
    UpdateJob other{b.id, b.title, "https://example.invalid/b", "1.1", b.id};
    SDL_LockMutex(s.mutex);
    s.manuallyPaused = {paused, data};
    s.restored = {waiting, other};
    SDL_UnlockMutex(s.mutex);
    s.forget(a.id);
    std::vector<UpdateJob> gone;
    CHECK(s.manuallyPaused.empty() && s.restored.size() == 1 && s.restored[0].id == b.id);
    CHECK(s.takeCancelled(gone) && gone.size() == 1 && gone[0].id == data.id);
    s.restored.clear();
    s.close();
}

static void testCancel() {
    reset();
    auto exists = [](const std::string &path) { return std::filesystem::exists(path); };
    const std::string root = UpdateService::root();
    std::vector<UpdateJob> gone;
    const int installsBefore = installs;
    UpdateService s;
    CHECK(s.start());
    App slow = app("SLOW00001", "1.1"), next = app("SLOW00002", "1.1"), last = app("GAME00003", "1.1");
    const std::string part = UpdateService::updateBase(slow.id, "1.1") + ".part";
    CHECK(s.enqueue(slow) && s.enqueue(next) && s.enqueue(last));
    CHECK(waitFor([&] { return s.downloadActive; }) && exists(part));
    // Ждущее задание уходит сразу, активное не прерывается.
    CHECK(s.canCancel(last.id) && s.cancelDownload(last.id));
    CHECK(s.takeCancelled(gone) && gone.size() == 1 && gone[0].id == last.id);
    CHECK(!s.isQueued(last.id) && s.isQueued(slow.id));
    CHECK(slurp(UpdateService::queuePath()).find(last.id) == std::string::npos);
    // Активное останавливается, файл удаляется, очередь идет дальше.
    CHECK(s.cancelDownload(slow.id));
    CHECK(waitFor([&] { return s.takeCancelled(gone); }) && gone[0].id == slow.id);
    CHECK(!exists(part) && !s.isQueued(slow.id) && s.hasFailedUpdate(slow));
    CHECK(waitFor([&] { return s.downloadActive && s.snapshot().id == next.id; }));
    // Загрузка на паузе.
    CHECK(s.pauseDownload(next.id) && waitFor([&] { return s.isManuallyPaused(next.id); }));
    CHECK(exists(UpdateService::pausedPath(next.id)) && s.cancelDownload(next.id));
    CHECK(!exists(UpdateService::pausedPath(next.id)) && !s.isManuallyPaused(next.id));
    CHECK(!exists(UpdateService::updateBase(next.id, "1.1") + ".part"));
    CHECK(waitFor([&] { return !s.busy(); }) && !s.canCancel(next.id));
    CHECK(!s.cancelDownload(next.id) && installs == installsBefore);
    std::vector<std::pair<std::string, bool>> done;
    CHECK(!s.takeCompleted(done));
    // Отказ помнится после перезапуска, но не мешает следующей версии.
    {
        UpdateService later;
        CHECK(later.start() && later.hasFailedUpdate(last));
        CHECK(!later.hasFailedUpdate(app(last.id, "1.2")));
        later.close();
    }
    // Отмененное обновление можно поставить снова вручную.
    CHECK(s.enqueue(last) && !s.hasFailedUpdate(last) && finish(s)[0].second);
    s.close();
    CHECK(UpdateService::loadPendingJobs().empty());
    // Загрузка магазина и файл VPK пользователя.
    reset();
    UpdateService t;
    CHECK(t.start());
    StoreRelease r;
    r.id = r.title = "SLOW00009";
    r.version = "1.0";
    r.downloadUrl = "https://example.invalid/shop";
    const std::string shop = UpdateService::storeJobId(r.id);
    CHECK(t.enqueueStore(r) && waitFor([&] { return t.downloadActive; }));
    CHECK(exists(root + "/" + shop + ".part"));
    copyFile("good.zip", "mine.vpk");
    App mine = app("VPK_MINE", "");
    mine.isVpk = true;
    mine.packageTitleId = "GAME00007";
    mine.packagePath = "mine.vpk";
    CHECK(t.enqueuePackage(mine) && t.cancelDownload(mine.id) && exists("mine.vpk"));
    CHECK(t.cancelDownload(shop) && waitFor([&] { return !t.busy(); }));
    CHECK(!exists(root + "/" + shop + ".part") && !t.canCancel(shop));
    CHECK(UpdateService::loadPendingJobs().empty());
    t.close();
}
static void testTrophiesLoadInBackground() {
    static std::atomic<int> reads;
    static std::atomic<bool> release;
    reads = 0;
    release = false;
    testTrophies = [](const std::string &id) {
        ++reads;
        while (!release)
            SDL_Delay(1);
        TrophyInfo info;
        info.total = id == "GAME00001" ? 10 : 0;
        return info;
    };
    TrophyLoader loader;
    CHECK(loader.start());
    App a = app("GAME00001", ""), b = app("GAME00002", "");
    CHECK(loader.get(a).total == 0 && loader.get(b).total == 0); // Не ждет чтения.
    release = true;
    CHECK(waitFor([&] { return loader.get(a).total == 10 && reads == 2; }));
    CHECK(loader.get(b).total == 0 && reads == 2);
    loader.close();
    testTrophies = nullptr;
}

// Неудачная картинка не запрашивается снова при каждой перерисовке.
static void testFailedImageWaits() {
    StoreIconLoader loader;
    CHECK(loader.start());
    const std::string url = "https://127.0.0.1:1/x.png", path = "missing.card";
    auto idle = [&] {
        SDL_LockMutex(loader.mutex);
        bool result = loader.pending.empty();
        SDL_UnlockMutex(loader.mutex);
        return result;
    };
    loader.request(url, path, "X");
    CHECK(!idle());
    CHECK(waitFor(idle));
    loader.request(url, path, "X");
    CHECK(idle());
    SDL_LockMutex(loader.mutex);
    loader.retryAt[path] = SDL_GetTicks();
    SDL_UnlockMutex(loader.mutex);
    loader.request(url, path, "X");
    CHECK(!idle());
    CHECK(waitFor(idle));
    loader.close();
}

// Ожидание повтора не считается работой и не меняет отпечаток состояния.
static void testWaitingQueueIsQuiet() {
    reset();
    UpdateService s;
    CHECK(s.start());
    bool working = true;
    size_t empty = s.uiState(working);
    CHECK(!working);
    CHECK(s.enqueue(app("DEAD00001", "1.1"), false));
    CHECK(waitFor([&] {
        SDL_LockMutex(s.mutex);
        bool waiting = !s.active && s.queue.size() == 1 && s.queue[0].retryAt;
        SDL_UnlockMutex(s.mutex);
        return waiting;
    }));
    size_t first = s.uiState(working);
    CHECK(!working && first != empty && s.busy() && s.snapshot().id.empty());
    SDL_Delay(50);
    CHECK(s.uiState(working) == first && !working);
    s.close();
}

static void testCatalogEtag() {
    std::string etag;
    CHECK(parseEtagHeader("ETag: W/\"abc\"\r\n", etag) && etag == "W/\"abc\"");
    CHECK(!parseEtagHeader("Content-Length: 5\r\n", etag) && etag == "W/\"abc\"");
    { std::ofstream("catalog.tsv") << "content"; }
    writeStoreCatalogEtag("catalog.tsv", etag);
    CHECK(readStoreCatalogEtag("catalog.tsv") == etag);
    // Измененный или удаленный каталог нужно скачать заново.
    { std::ofstream("catalog.tsv") << "cut"; }
    CHECK(readStoreCatalogEtag("catalog.tsv").empty());
    std::filesystem::remove("catalog.tsv");
    CHECK(readStoreCatalogEtag("catalog.tsv").empty());
}

static void testTaskList() {
    reset();
    UpdateService s;
    CHECK(s.start() && s.tasks().empty());
    App slow = app("SLOW00001", "1.1"), next = app("SLOW00002", "1.1"), last = app("GAME00003", "1.1");
    CHECK(s.enqueue(slow) && s.enqueue(next) && s.enqueue(last));
    CHECK(waitFor([&] { return s.downloadActive; }));
    auto tasks = s.tasks();
    CHECK(tasks.size() == 3 && tasks[0].id == slow.id && tasks[0].canPause && tasks[0].canCancel &&
          tasks[0].state == DownloadTask::downloading && tasks[1].id == next.id &&
          tasks[1].state == DownloadTask::waiting && !tasks[1].canPause && tasks[2].id == last.id);
    CHECK(s.pauseDownload(slow.id) && waitFor([&] { return s.isManuallyPaused(slow.id); }));
    tasks = s.tasks();
    CHECK(tasks.back().id == slow.id && tasks.back().state == DownloadTask::paused);
    s.cancelDownload(slow.id);
    s.cancelDownload(last.id);
    CHECK(waitFor([&] { return s.downloadActive && s.cancelDownload(next.id); }));
    CHECK(waitFor([&] { return !s.busy(); }) && s.tasks().empty());
    s.close();
}

static void testNewReleases() {
    std::vector<StoreRelease> releases(12);
    for (int i = 0; i < 12; ++i)
        releases[i].date = i == 0 ? "2099-01-01" : "2026-03-04";
    CHECK(storeNewSince(releases) == "2026-02-25");
    CHECK(storeNewSince({}).empty());
}

// Очередь уходит плагину на время игры, а докачанные им файлы сразу устанавливаются.
static void testHandover() {
    reset();
    const std::string list = UpdateService::handoffPath("list"),
                      lock = UpdateService::handoffPath("lock");
    auto title = [](const UpdateJob &job) { return "T " + job.title; };
    App slow = app("SLOW00001", "1.1"), next = app("GAME00002", "1.1");
    const std::string part = UpdateService::updateBase(slow.id, "1.1") + ".part";
    {
        UpdateService s;
        CHECK(s.start() && s.handOver(title, false).empty() && !std::filesystem::exists(list));
        CHECK(s.enqueue(slow) && s.enqueue(next));
        CHECK(waitFor([&] { return s.downloadActive; }));
        CHECK(s.pauseForLaunch());
        const auto titles = s.handOver(title, true);
        CHECK(titles.size() == 2 && titles[0] == "T " + slow.title);
        CHECK(slurp(list) == "HDL1\n" + part + "\t" + slow.latestVpkUrl + "\t0\t0\n" +
                                 UpdateService::updateBase(next.id, "1.1") + ".part\t" +
                                 next.latestVpkUrl + "\t1\t0\n");
        s.close();
    }
    // Плагин докачал первый файл и еще не отпустил его.
    copyFile("good.zip", part);
    std::ofstream(part + ".done")
        << std::filesystem::file_size(part) << '\n' << slow.latestVpkUrl << '\n';
    std::ofstream(lock) << "1";
    const int before = downloads, installed = installs;
    {
        UpdateService s;
        CHECK(s.start() && !std::filesystem::exists(list));
        s.restorePausedDownload();
        SDL_Delay(300);
        CHECK(downloads == before && installs == installed);
        std::filesystem::remove(lock);
        CHECK(waitFor([&] { return !s.busy(); }));
        // Первый не скачивался заново, второй скачан обычным путем.
        CHECK(downloads == before + 1 && installs == installed + 2);
        CHECK(!std::filesystem::exists(part + ".done"));
        s.close();
    }
    // Метка от другого адреса или размера не считается.
    { std::ofstream("build/x.part") << "12345"; }
    { std::ofstream("build/x.part.done") << "5\nhttps://a/1\n"; }
    CHECK(UpdateService::finishedPart("build/x.part", "https://a/1"));
    CHECK(!UpdateService::finishedPart("build/x.part", "https://a/2"));
    { std::ofstream("build/x.part") << "1234"; }
    CHECK(!UpdateService::finishedPart("build/x.part", "https://a/1"));
    // Забытая метка занятости не останавливает загрузку навсегда.
    UpdateService::releaseWaitMs = 300;
    { std::ofstream(lock) << "1"; }
    UpdateService s;
    CHECK(s.start() && s.enqueue(next) && waitFor([&] { return !s.busy(); }));
    CHECK(!std::filesystem::exists(lock));
    s.close();
}

int main() {
    UpdateService::testDownload = fakeDownload;
    UpdateService::testInstall = fakeInstall;
    testArchives();
    testFailedInstallIsDownloadedAgain();
    testVersionsAreNotMixed();
    testDeadServerDoesNotBlockQueue();
    testQueueSurvivesLaunch();
    testIncompleteGameData();
    testBackupsAreRead();
    testMetadataKeepsCoverIndices();
    testSpaceEstimate();
    testQueueReservesSpace();
    testUninstallRules();
    testCancel();
    testTrophiesLoadInBackground();
    testFailedImageWaits();
    testWaitingQueueIsQuiet();
    testCatalogEtag();
    testTaskList();
    testNewReleases();
    testSelfUpdate();
    testChargingOnly();
    testHandover();
    std::printf("%s\n", failures ? "install queue: FAIL" : "install queue: PASS");
    return failures ? 1 : 0;
}
