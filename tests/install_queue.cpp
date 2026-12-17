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
    release.checkedAt = 123;
    writeSelfRelease("self.tsv", release);
    other = readSelfRelease("self.tsv");
    CHECK(other.version == release.version && other.url == url && other.checkedAt == 123);
    other.version = appVersion;
    CHECK(!selfUpdateAvailable(other));
    other.version = "9/../x";
    CHECK(!validSelfRelease(other));

    UpdateService s;
    CHECK(s.start());
    App a = app(selfTitleId, "99.0.0");
    installs = 0;
    // Чужой пакет не сохраняем.
    CHECK(s.enqueue(a, false) && !finish(s)[0].second);
    CHECK(!std::filesystem::exists(UpdateService::selfPackagePath("99.0.0")));
    copyFile("self.zip", "good.zip");
    CHECK(s.enqueue(a, false) && finish(s)[0].second);
    CHECK(std::filesystem::exists(UpdateService::selfPackagePath("99.0.0")));
    CHECK(installs == 0);
    s.close();
}

static void testUninstallRules() {
    reset();
    App a = app("GAME00001", "1.1");
    a.imageRoot = "ux0:app/GAME00001/sce_sys/";
    CHECK(canUninstall(a));
    for (const char *id : {"NPXS10000", "VLCH00001", "HZNSTR001", "bad"}) {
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
    testSelfUpdate();
    std::printf("%s\n", failures ? "install queue: FAIL" : "install queue: PASS");
    return failures ? 1 : 0;
}
