#pragma once

// Очередь загрузки и установки обновлений и пакетов VPK.

static std::string vpkSyntheticId(const std::string &path) {
    char id[10];
    snprintf(id, sizeof id, "VPK%06X", hashstr(path) & 0xffffffu);
    return id;
}
struct UpdateJob {
    std::string id, title, url, version, packageId, localPath;
    bool autoInstall = true, packageInstall = false;
    std::string gameUrl, gamePath;
    bool storeInstall = false;
    int stage = 0;      // 0: VPK, 1: игровые данные, 2: приложение стоит, нужны только данные.
    int failures = 0;   // Временные сбои подряд.
    Uint32 retryAt = 0; // 0: задание можно начинать сразу.
    bool automatic = false; // Поставлено автообновлением, а не пользователем.
};
struct UpdateProgress {
    std::string id, title;
    uint64_t received = 0, total = 0;
    int phase = 0;
    bool packageInstall = false;
};

// Строка экрана загрузок.
struct DownloadTask {
    enum State { downloading, installing, unpacking, waiting, paused, receiving };
    std::string id, title;
    State state = waiting;
    uint64_t received = 0, total = 0;
    bool canPause = false, canCancel = false;
    // Только для приёма по FTP.
    std::string path;
    double bytesPerSecond = 0;
};

// Ограничивает частоту публикации прогресса, сохраняя немедленное обновление
// при первом событии и появлении известного размера файла.
struct DownloadProgressThrottle {
    Uint32 lastPublished = 0;
    uint64_t lastTotal = 0;
    bool published = false;

    bool shouldPublish(Uint32 now, uint64_t total) {
        if (!published || total != lastTotal || (Uint32)(now - lastPublished) >= 100) {
            published = true;
            lastPublished = now;
            lastTotal = total;
            return true;
        }
        return false;
    }
};
static std::string formatDownloadProgress(uint64_t received, uint64_t total, bool russian) {
    const char *unit =
        total >= 1024ULL * 1024 * 1024 ? (russian ? "ГБ" : "GB") : (russian ? "МБ" : "MB");
    double divisor = total >= 1024ULL * 1024 * 1024 ? 1024.0 * 1024 * 1024 : 1024.0 * 1024;
    char value[112];
    std::snprintf(value, sizeof value, "%s (%.2f/%.2f %s)", russian ? "Загрузка" : "Downloading",
                  received / divisor, total / divisor, unit);
    return value;
}

// Рекурсивно удаляет временный каталог распаковки.
static bool removeTree(const std::string &path) {
#ifdef __vita__
    SceIoStat st{};
    if (sceIoGetstat(path.c_str(), &st) < 0)
        return true;
    if (SCE_S_ISDIR(st.st_mode)) {
        SceUID d = sceIoDopen(path.c_str());
        if (d >= 0) {
            SceIoDirent ent{};
            while (sceIoDread(d, &ent) > 0) {
                std::string n = ent.d_name;
                if (n != "." && n != "..")
                    removeTree(path + "/" + n);
                std::memset(&ent, 0, sizeof ent);
            }
            sceIoDclose(d);
        }
        return sceIoRmdir(path.c_str()) >= 0;
    }
    return sceIoRemove(path.c_str()) >= 0;
#else
    struct stat st{};
    if (stat(path.c_str(), &st) != 0)
        return true;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path.c_str());
        if (!d)
            return false;
        while (dirent *e = readdir(d)) {
            std::string n = e->d_name;
            if (n != "." && n != "..")
                removeTree(path + "/" + n);
        }
        closedir(d);
        return rmdir(path.c_str()) == 0;
    }
    return std::remove(path.c_str()) == 0;
#endif
}

// Удаляем архив только после успешного завершения задания.
static void removeInstalledArchive(const std::string &path) {
    if (path.empty())
        return;
    if (std::remove(path.c_str()) != 0) {
        char detail[256];
        std::snprintf(detail, sizeof(detail), "path=%s", path.c_str());
        startupMark("install.archive.remove_failed", detail);
    }
}

#ifdef __vita__
static uint32_t readBe32(const uint8_t *p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}
static void writeFakePackageHeader(const uint8_t *data, uint32_t size, uint8_t out[16]) {
    SHA1_CTX ctx;
    uint8_t digest[20], buf[64]{};
    sha1_init(&ctx);
    sha1_update(&ctx, data, size);
    sha1_final(&ctx, digest);
    std::memcpy(buf, digest + 4, 8);
    std::memcpy(buf + 8, digest + 4, 8);
    std::memcpy(buf + 16, digest + 12, 4);
    buf[20] = digest[16];
    buf[21] = digest[1];
    buf[22] = digest[2];
    buf[23] = digest[3];
    std::memcpy(buf + 24, buf + 16, 8);
    sha1_init(&ctx);
    sha1_update(&ctx, buf, sizeof buf);
    sha1_final(&ctx, digest);
    std::memcpy(out, digest, 16);
}
// Подготавливает служебные данные пакета для установщика Vita.
static bool makePackageHead(const std::string &folder) {
    std::string headPath = folder + "/sce_sys/package/head.bin";
    SceIoStat st{};
    if (sceIoGetstat(headPath.c_str(), &st) >= 0)
        return true;
    auto values = sfo(folder + "/sce_sys/param.sfo");
    auto title = values.find("TITLE_ID");
    if (title == values.end() || !validId(title->second))
        return false;
    std::vector<uint8_t> image(head, head + size_head);
    std::string content = "EP9000-" + title->second + "_00-0000000000000000";
    auto cid = values.find("CONTENT_ID");
    if (cid != values.end() && !cid->second.empty())
        content = cid->second;
    std::memset(image.data() + 0x30, 0, 48);
    std::memcpy(image.data() + 0x30, content.data(), std::min<size_t>(content.size(), 48));
    uint32_t len = readBe32(image.data() + 0xD0);
    if (len + 16 > image.size())
        return false;
    uint8_t hmac[16];
    writeFakePackageHeader(image.data(), len, hmac);
    std::memcpy(image.data() + len, hmac, 16);
    uint32_t off = readBe32(image.data() + 8);
    len = readBe32(image.data() + 0x10);
    uint32_t out = readBe32(image.data() + 0xD4);
    if (len < 64 || off + len > image.size() || out + 16 > image.size())
        return false;
    writeFakePackageHeader(image.data() + off, len - 64, hmac);
    std::memcpy(image.data() + out, hmac, 16);
    len = readBe32(image.data() + 0xE8);
    if (len + 16 > image.size())
        return false;
    writeFakePackageHeader(image.data(), len, hmac);
    std::memcpy(image.data() + len, hmac, 16);
    makeDirectories(folder + "/sce_sys/package");
    FILE *f = std::fopen(headPath.c_str(), "wb");
    if (!f)
        return false;
    bool ok = std::fwrite(image.data(), 1, image.size(), f) == image.size();
    std::fclose(f);
    return ok;
}
#endif

// Управляет очередью загрузок и установок. Состояние передается интерфейсу через защищенные данные прогресса.
struct UpdateService {
    SDL_mutex *mutex = nullptr;
    SDL_cond *cond = nullptr;
    SDL_Thread *thread = nullptr;
    bool stop = false, active = false, downloadActive = false, downloadPaused = false;
    bool pauseSaveFailed = false;
    std::atomic<bool> pauseRequested{false};
    std::atomic<bool> manualPauseRequested{false};
    // Автоматическая загрузка или установка ждет зарядки.
    std::atomic<bool> automaticHeld{false}, installHeld{false};
    std::string manualPauseId;
    // Загрузка, которую нужно не приостановить, а отменить.
    std::string cancelId;
    std::vector<UpdateJob> cancelled;
    std::vector<UpdateJob> manuallyPaused;
    static constexpr int maxFailures = 6;
    static constexpr uint64_t progressBytes = 256 * 1024;
    bool attemptProgress = false; // Только для рабочего потока.
    std::vector<UpdateJob> queue;
    // Загружаемое задание и задания прошлого запуска, ожидающие сеть.
    UpdateJob activeJob;
    std::vector<UpdateJob> restored;
    std::string savedQueue;
    std::map<std::string, std::string> installedVersions;
    std::set<std::string> failedUpdates;
    // Отмененные обновления: Title ID и версия. Автозагрузка ждет следующей версии даже после перезапуска.
    std::map<std::string, std::string> declinedUpdates;
    // Установленные приложения без распакованных игровых данных, ключ: Title ID.
    std::map<std::string, UpdateJob> incomplete;
#ifndef __vita__
    // Подмена сети и установщика в тестах на компьютере.
    static inline int (*testDownload)(const UpdateJob &, const std::string &,
                                      UpdateService *) = nullptr;
    static inline bool (*testInstall)(const UpdateJob &, const std::string &) = nullptr;
#endif
    UpdateProgress progress;
    std::vector<std::pair<std::string, bool>> completed;
    std::map<std::string, std::string> installedPackages;
    static std::string resumeStatePath() {
#ifdef __vita__
        return HORIZON_DATA_DIR "/update_resume.tsv";
#else
        return "build/update_resume.tsv";
#endif
    }
    static std::string queuePath() {
#ifdef __vita__
        return HORIZON_DATA_DIR "/update_queue.tsv";
#else
        return "build/update_queue.tsv";
#endif
    }
    static std::string pausedDirectory() {
#ifdef __vita__
        return HORIZON_DATA_DIR "/paused";
#else
        return "build/paused";
#endif
    }
    static std::string incompleteDirectory() {
#ifdef __vita__
        return HORIZON_DATA_DIR "/incomplete";
#else
        return "build/incomplete";
#endif
    }
    static std::string incompletePath(const std::string &packageId) {
        return incompleteDirectory() + "/" + packageId + ".tsv";
    }
    // Отметку ставим до распаковки, чтобы она пережила и внезапное выключение.
    void markIncomplete(UpdateJob job) {
        job.stage = 2;
        job.url = job.gameUrl;
        SDL_LockMutex(mutex);
        incomplete[job.packageId] = job;
        SDL_UnlockMutex(mutex);
        makeDirectories(incompleteDirectory());
        if (!saveResumeState(job, incompletePath(job.packageId)))
            startupMark("store.incomplete.save_failed", job.packageId.c_str());
    }
    void clearIncomplete(const std::string &packageId) {
        SDL_LockMutex(mutex);
        bool found = incomplete.erase(packageId) != 0;
        SDL_UnlockMutex(mutex);
        if (found)
            for (const char *suffix : {"", ".bak", ".tmp"})
                std::remove((incompletePath(packageId) + suffix).c_str());
    }
    bool isIncomplete(const std::string &packageId) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        bool found = incomplete.count(packageId) != 0;
        SDL_UnlockMutex(mutex);
        return found;
    }
    // Повторяет распаковку игровых данных без переустановки приложения.
    bool enqueueIncomplete(const std::string &packageId, UpdateJob &job) {
        if (!thread)
            return false;
        SDL_LockMutex(mutex);
        auto it = incomplete.find(packageId);
        bool ok = it != incomplete.end();
        if (ok) {
            job = it->second;
            ok = activeJob.id != job.id && !(active && progress.id == job.id) &&
                 !containsJob(queue, job.id) && !containsJob(manuallyPaused, job.id);
        }
        if (ok) {
            queue.push_back(job);
            persistQueue();
            SDL_CondSignal(cond);
        }
        SDL_UnlockMutex(mutex);
        return ok;
    }
    static std::string pausedPath(const std::string &id) {
        return pausedDirectory() + "/" + id + ".tsv";
    }
    static void removePausedState(const std::string &id) {
        std::string path = pausedPath(id);
        for (const char *suffix : {"", ".bak", ".tmp"})
            std::remove((path + suffix).c_str());
    }
    static void removeResumeState() {
        std::string path = resumeStatePath();
        std::remove(path.c_str());
        std::remove((path + ".bak").c_str());
        std::remove((path + ".tmp").c_str());
    }
    static std::string jobRow(const UpdateJob &job) {
        std::ostringstream f;
        f << job.id << '\t' << sanitizeField(job.title) << '\t' << job.url << '\t' << job.version
          << '\t' << job.packageId << '\t' << (job.autoInstall ? 1 : 0) << '\t' << job.gameUrl
          << '\t' << job.gamePath << '\t' << (job.storeInstall ? 1 : 0) << '\t' << job.stage
          << '\t' << (job.automatic ? 1 : 0) << '\n';
        return f.str();
    }
    static bool parseJob(const std::string &line, UpdateJob &job) {
        std::vector<std::string> c;
        std::istringstream row(line);
        std::string field;
        while (std::getline(row, field, '\t'))
            c.push_back(field);
        if (c.size() < 6 || !validId(c[0]) || c[2].rfind("https://", 0) != 0)
            return false;
        job = {c[0], c[1], c[2], c[3], c[4], {}, c[5] != "0", false};
        if (c.size() >= 10) {
            job.gameUrl = c[6];
            job.gamePath = c[7];
            job.storeInstall = c[8] == "1";
            job.packageInstall = job.storeInstall;
            job.stage = c[9] == "1" ? 1 : c[9] == "2" ? 2 : 0;
        }
        job.automatic = c.size() >= 11 && c[10] == "1";
        return true;
    }
    static bool writeState(const std::string &path, const std::string &content) {
        std::string temporary = path + ".tmp";
        std::ofstream f(temporary, std::ios::trunc);
        if (!f)
            return false;
        f << content;
        f.close();
        if (!f) {
            std::remove(temporary.c_str());
            return false;
        }
        return replaceWithBackup(path, temporary);
    }
    static std::ifstream openState(const std::string &path) {
        std::ifstream f(path);
        if (!f) {
            f.clear();
            f.open(path + ".bak");
        }
        return f;
    }
    // Записывает параметры прерванной загрузки для продолжения после возврата.
    static bool saveResumeState(const UpdateJob &job, const std::string &destination = {}) {
        return writeState(destination.empty() ? resumeStatePath() : destination, jobRow(job));
    }
    // Восстанавливает задание из сохраненного состояния.
    static bool loadResumeState(UpdateJob &job, const std::string &source = {}) {
        std::ifstream f = openState(source.empty() ? resumeStatePath() : source);
        std::string line;
        return std::getline(f, line) && parseJob(line, job);
    }
    // Все незавершенные загрузки прошлого запуска. Журнал активной загрузки новее очереди.
    static std::vector<UpdateJob> loadPendingJobs() {
        std::vector<UpdateJob> jobs;
        auto add = [&](const UpdateJob &job) {
            if (!containsJob(jobs, job.id))
                jobs.push_back(job);
        };
        UpdateJob job;
        if (loadResumeState(job))
            add(job);
        std::ifstream f = openState(queuePath());
        std::string line;
        while (std::getline(f, line))
            if (parseJob(line, job))
                add(job);
        return jobs;
    }
    static bool containsJob(const std::vector<UpdateJob> &jobs, const std::string &id) {
        return std::any_of(jobs.begin(), jobs.end(),
                           [&](const UpdateJob &job) { return job.id == id; });
    }
    // Вызывается под mutex. Локальные VPK не пишем: их карточки находит сканирование.
    bool persistQueue() {
        std::string content;
        auto add = [&](const UpdateJob &job) {
            if (job.url.rfind("https://", 0) == 0)
                content += jobRow(job);
        };
        add(activeJob);
        for (const auto &job : queue)
            add(job);
        for (const auto &job : restored)
            if (job.id != activeJob.id && !containsJob(queue, job.id))
                add(job);
        if (content == savedQueue)
            return true;
        if (content.empty()) {
            for (const char *suffix : {"", ".bak", ".tmp"})
                std::remove((queuePath() + suffix).c_str());
        } else if (!writeState(queuePath(), content)) {
            startupMark("update.queue.save_failed");
            return false;
        }
        savedQueue = content;
        return true;
    }
    // Пустое задание снимает отметку, например перед началом установки.
    void setActiveJob(const UpdateJob &job) {
        SDL_LockMutex(mutex);
        activeJob = job;
        persistQueue();
        SDL_UnlockMutex(mutex);
    }
    // Вызывается под mutex. Возвращает первое задание, которому не нужно ждать повтора.
    int nextReadyJob(Uint32 now, Uint32 *wait = nullptr) const {
        for (size_t i = 0; i < queue.size(); ++i) {
            Sint32 left = queue[i].retryAt ? (Sint32)(queue[i].retryAt - now) : 0;
            if (left <= 0)
                return (int)i;
            if (wait)
                *wait = std::min(*wait, (Uint32)left);
        }
        return -1;
    }
    static bool networkConnected() {
#ifdef __vita__
        int state = 0;
        return sceNetCtlInetGetState(&state) >= 0 && state == SCE_NETCTL_STATE_CONNECTED;
#else
        return true;
#endif
    }
    // Вызывается под mutex. Откладывает задание в конец очереди, чтобы не задерживать остальные.
    // После серии сбоев при работающей сети переводит его на ручную паузу.
    void scheduleRetry(UpdateJob job) {
        if (attemptProgress)
            job.failures = 0;
        if (networkConnected())
            ++job.failures;
        if (job.failures >= maxFailures) {
            job.failures = 0;
            job.retryAt = 0;
            makeDirectories(pausedDirectory());
            if (saveResumeState(job, pausedPath(job.id))) {
                startupMark("update.retry.parked", job.id.c_str());
                manuallyPaused.push_back(job);
                activeJob = {};
                progress = {};
                removeResumeState();
                persistQueue();
                return;
            }
            job.failures = maxFailures - 1;
        }
        static const Uint32 delays[] = {10000, 10000, 20000, 40000, 60000, 60000};
        job.retryAt = SDL_GetTicks() + delays[std::min(job.failures, maxFailures - 1)];
        if (!job.retryAt)
            job.retryAt = 1;
        queue.push_back(job);
        activeJob = {};
        progress = {}; // До повтора задание показываем как ожидающее в очереди.
        persistQueue();
    }
    // Вызывается под mutex после остановки сетевого потока задания.
    bool parkManualJob(const UpdateJob &job) {
        if (!manualPauseRequested || manualPauseId != job.id)
            return false;
        makeDirectories(pausedDirectory());
        if (!saveResumeState(job, pausedPath(job.id))) {
            // Оставляем общее состояние восстановления, если диск недоступен.
            pauseRequested = true;
            pauseSaveFailed = true;
            manualPauseRequested = false;
            manualPauseId.clear();
            return false;
        }
        manuallyPaused.push_back(job);
        activeJob = {};
        removeResumeState();
        persistQueue();
        manualPauseRequested = false;
        manualPauseId.clear();
        downloadPaused = false;
        progress = {};
        return true;
    }
    // Удаляет все скачанное заданием. Файл VPK, который пользователь положил сам, не трогаем.
    static void removeDownloadFiles(const UpdateJob &job) {
        if (job.packageInstall && !job.localPath.empty())
            return;
        const std::string base = job.storeInstall || job.packageInstall
                                     ? root() + "/" + job.id
                                     : updateBase(job.id, job.version);
        for (const char *suffix : {".part", ".part.done", ".vpk", ".data.part", ".data.part.done",
                                   ".data.zip"})
            std::remove((base + suffix).c_str());
    }
    static std::string declinedPath() {
        return root() + "/declined.tsv";
    }
    // Вызывается под mutex.
    void saveDeclined() {
        std::string content;
        for (const auto &entry : declinedUpdates)
            content += entry.first + '\t' + entry.second + '\n';
        makeDirectories(root());
        if (!writeState(declinedPath(), content))
            startupMark("update.declined.save_failed");
    }
    // Вызывается под mutex, когда задание уже убрано из всех списков.
    void dropJob(const UpdateJob &job) {
        removePausedState(job.id);
        UpdateJob resume;
        if (loadResumeState(resume) && resume.id == job.id)
            removeResumeState();
        removeDownloadFiles(job);
        // Автозагрузка не должна сразу начать отмененное обновление заново.
        if (!job.storeInstall && !job.packageInstall)
            declinedUpdates[job.id] = job.version, saveDeclined();
        if (progress.id == job.id)
            progress = {};
        persistQueue();
        cancelled.push_back(job);
        startupMark("update.cancelled", job.id.c_str());
        if (cond)
            SDL_CondBroadcast(cond);
    }
    // Вызывается под mutex после остановки сетевого потока задания.
    bool finishCancelled(const UpdateJob &job) {
        if (cancelId.empty() || cancelId != job.id)
            return false;
        cancelId.clear();
        manualPauseRequested = false;
        manualPauseId.clear();
        downloadPaused = false;
        pauseSaveFailed = false;
        activeJob = {};
        dropJob(job);
        return true;
    }
    // Вызывается под mutex. Отменить можно все, что еще не передано установщику.
    bool waitingJob(const std::string &id) const {
        return containsJob(queue, id) || containsJob(manuallyPaused, id) ||
               containsJob(restored, id);
    }
    bool canCancel(const std::string &id) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        bool ok = (progress.id == id && progress.phase == 1 && downloadActive) || waitingJob(id);
        SDL_UnlockMutex(mutex);
        return ok;
    }
    // Отменяет загрузку и удаляет скачанную часть.
    bool cancelDownload(const std::string &id) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        bool ok = false;
        if (progress.id == id && progress.phase == 1 && downloadActive) {
            // Файл еще открыт сетевым потоком, он закончит отмену сам.
            cancelId = manualPauseId = id;
            manualPauseRequested = true;
            ok = true;
        } else if (waitingJob(id)) {
            UpdateJob job;
            for (auto *jobs : {&restored, &manuallyPaused, &queue})
                for (auto it = jobs->begin(); it != jobs->end();)
                    if (it->id == id) {
                        job = *it;
                        it = jobs->erase(it);
                    } else
                        ++it;
            dropJob(job);
            ok = true;
        }
        SDL_UnlockMutex(mutex);
        return ok;
    }
    bool takeCancelled(std::vector<UpdateJob> &out) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        out.clear();
        out.swap(cancelled);
        SDL_UnlockMutex(mutex);
        return !out.empty();
    }
    static uint64_t fileSize(const std::string &path) {
#ifdef __vita__
        SceIoStat st{};
        return sceIoGetstat(path.c_str(), &st) >= 0 && st.st_size > 0 ? (uint64_t)st.st_size : 0;
#else
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f)
            return 0;
        auto n = f.tellg();
        return n > 0 ? (uint64_t)n : 0;
#endif
    }
    static std::string root() {
#ifdef __vita__
        return "ux0:data/Horizon/updates";
#else
        return "build/updates";
#endif
    }
    // Обновляет состояние прогресса под мьютексом рабочего потока.
    static std::string selfPackagePath(const std::string &version) {
#ifdef __vita__
        return "ux0:vpk/Horizon-" + version + ".vpk";
#else
        return "build/vpk/Horizon-" + version + ".vpk";
#endif
    }
    // Horizon не заменяет сам себя: проверенный VPK кладем в ux0:vpk для VitaShell.
    static bool saveSelfPackage(const std::string &vpk, const std::string &version) {
        if (!packageHasTitle(vpk, selfTitleId))
            return false;
        std::string target = selfPackagePath(version);
        makeDirectories(target.substr(0, target.rfind('/')));
        std::remove(target.c_str());
        return std::rename(vpk.c_str(), target.c_str()) == 0;
    }
    // Размер установленного релиза. 0 означает, что каталог не сообщает размер.
    static uint64_t installedSpace(const StoreRelease &r, bool appInstalled) {
        const uint64_t limit = UINT64_MAX / 8;
        return (appInstalled ? 0 : std::min(r.sizeBytes, limit)) + std::min(r.gameFilesBytes, limit);
    }
    // Сколько релиз еще займет после установки: уже скачанная часть место заняла.
    static uint64_t remainingSpace(const StoreRelease &r, bool appInstalled) {
        std::string base = root() + "/" + storeJobId(r.id);
        auto missing = [&](const char *partial, const char *complete, uint64_t size) {
            return size - std::min(size, std::max(fileSize(base + partial), fileSize(base + complete)));
        };
        const uint64_t data = installedSpace(r, true), package = installedSpace(r, appInstalled) - data;
        return (package ? missing(".part", ".vpk", package) : 0) +
               (data ? missing(".data.part", ".data.zip", data) : 0);
    }
    // Нижняя оценка места: до конца установки на карте лежат и архивы, и распакованные файлы.
    static uint64_t requiredSpace(const StoreRelease &r, bool appInstalled) {
        return installedSpace(r, appInstalled) + remainingSpace(r, appInstalled);
    }
    // Установки магазина, которые уже выполняются или стоят в очереди: Title ID и признак,
    // что остались только игровые данные. Загрузки на паузе сюда не входят.
    std::map<std::string, bool> queuedStoreInstalls() {
        std::map<std::string, bool> result;
        if (!mutex)
            return result;
        SDL_LockMutex(mutex);
        auto add = [&](const UpdateJob &job) {
            if (job.storeInstall)
                result[job.packageId] = job.stage == 2;
        };
        add(activeJob);
        for (const auto *jobs : {&queue, &restored})
            for (const auto &job : *jobs)
                add(job);
        SDL_UnlockMutex(mutex);
        return result;
    }
    // Место, которое займут другие установки из очереди.
    static uint64_t reservedSpace(const std::map<std::string, bool> &queued,
                                  const std::vector<StoreRelease> &releases,
                                  const std::string &exceptId) {
        uint64_t total = 0;
        for (const auto &entry : queued) {
            if (entry.first == exceptId)
                continue;
            auto it = std::find_if(releases.begin(), releases.end(),
                                   [&](const StoreRelease &r) { return r.id == entry.first; });
            if (it != releases.end())
                total = std::min(UINT64_MAX / 4, total + remainingSpace(*it, entry.second));
        }
        return total;
    }
    static void setProgress(UpdateService *self, const UpdateProgress &p) {
        SDL_LockMutex(self->mutex);
        self->progress = p;
        if (self->cond)
            SDL_CondBroadcast(self->cond);
        SDL_UnlockMutex(self->mutex);
    }
    // Пока идет игра, очередь докачивает плагин Horizon Download. Список заданий пишет Horizon,
    // lock существует, пока плагин работает с файлами.
    static std::string handoffPath(const char *extension) {
#ifdef __vita__
        return std::string("ux0:data/Horizon/download.") + extension;
#else
        return std::string("build/download.") + extension;
#endif
    }
    // Отзывает список: после этого плагин не начнет новую загрузку.
    static void takeBack() {
        std::remove(handoffPath("list").c_str());
    }
    static inline Uint32 releaseWaitMs = 20000;
    // Ждет, пока плагин закроет файл. Метка могла остаться и от внезапного выключения.
    static void waitForRelease(UpdateService *self) {
        const std::string lock = handoffPath("lock");
        const Uint32 from = SDL_GetTicks();
        while (fileSize(lock)) {
            if (self->pauseRequested || self->manualPauseRequested)
                return;
            if (SDL_GetTicks() - from >= releaseWaitMs) {
                startupMark("update.handoff.stale_lock");
                std::remove(lock.c_str());
                return;
            }
            SDL_Delay(100);
        }
    }
    // Плагин докачал файл целиком: рядом лежит метка с размером и адресом.
    static bool finishedPart(const std::string &path, const std::string &url) {
        std::ifstream f(path + ".done");
        uint64_t size = 0;
        std::string from;
        return f >> size >> from && size && from == url && size == fileSize(path);
    }
    // Передает незавершенные загрузки плагину. Вызывается после pauseForLaunch.
    // Возвращает названия для меню поверх игры, их номера записаны в списке.
    template <class Title>
    std::vector<std::string> handOver(Title title, bool automaticOnlyCharging) {
        std::vector<std::string> titles;
        takeBack();
        if (!mutex)
            return titles;
        std::string content;
        SDL_LockMutex(mutex);
        std::vector<UpdateJob> jobs;
        for (const auto *from : {&queue, &restored})
            for (const auto &job : *from)
                if (job.localPath.empty() && !containsJob(jobs, job.id))
                    jobs.push_back(job);
        for (const auto &job : jobs) {
            const std::string base = job.storeInstall || job.packageInstall
                                         ? root() + "/" + job.id
                                         : updateBase(job.id, job.version);
            bool added = false;
            auto add = [&](const std::string &part, const std::string &url) {
                if (url.rfind("https://", 0) != 0 || url.find_first_of("\t\n ") != std::string::npos ||
                    finishedPart(part, url))
                    return;
                content += part + '\t' + url + '\t' + std::to_string(titles.size()) + '\t' +
                           (job.automatic && automaticOnlyCharging ? "1" : "0") + '\n';
                added = true;
            };
            if (!job.storeInstall) {
                if (!fileSize(base + ".vpk"))
                    add(base + ".part", job.url);
            } else {
                if (job.stage == 0)
                    add(base + ".part", job.url);
                if (!job.gameUrl.empty() && !(job.stage == 2 && fileSize(base + ".data.zip")))
                    add(base + ".data.part", job.gameUrl);
            }
            if (added)
                titles.push_back(title(job));
        }
        SDL_UnlockMutex(mutex);
        if (content.empty())
            return titles;
        makeDirectories(root());
        const std::string path = handoffPath("list"), temporary = path + ".tmp";
        std::ofstream f(temporary, std::ios::trunc);
        f << "HDL1\n" << content;
        f.close();
        if (!f || std::rename(temporary.c_str(), path.c_str()) != 0) {
            std::remove(temporary.c_str());
            titles.clear();
        }
        startupMark("update.handoff", std::to_string(titles.size()).c_str());
        return titles;
    }
    static int download(const UpdateJob &job, const std::string &path, UpdateService *self) {
        waitForRelease(self);
        const bool finished = finishedPart(path, job.url);
        // Пауза или запуск игры могли прийти раньше: тогда метка еще понадобится.
        if (finished && !self->pauseRequested && !self->manualPauseRequested) {
            std::remove((path + ".done").c_str());
            self->attemptProgress = true;
            startupMark("update.handoff.finished", job.id.c_str());
            return 1;
        }
        if (!finished)
            std::remove((path + ".done").c_str());
        return downloadFile(job, path, self);
    }
    // Загружает пакет с поддержкой паузы и продолжения частичной загрузки.
    static int downloadFile(const UpdateJob &job, const std::string &path, UpdateService *self) {
        PerformanceScope perfScope("update.download");
#ifdef __vita__
        if (job.url.rfind("https://", 0) != 0)
            return 0;
        struct DownloadCtx {
            UpdateService *self;
            BigFile *out;
            const UpdateJob *job;
            uint64_t offset, received, total;
            bool writeFailed;
            uint64_t serverSize = 0; // Из Content-Range.
            DownloadProgressThrottle throttle;
            Uint32 lastCheckpoint = 0;
            bool checkpointWritten = false;

            void checkpoint() {
                Uint32 now = SDL_GetTicks();
                if (checkpointWritten && (Uint32)(now - lastCheckpoint) < 500u)
                    return;
                // Задание за время загрузки не меняется, поэтому записываем его один раз.
                // Позицию докачки дает размер файла.
                if (checkpointWritten || saveResumeState(*job)) {
                    checkpointWritten = true;
                    lastCheckpoint = now;
                }
            }

            void publish(uint64_t bytes) {
                if (throttle.shouldPublish(SDL_GetTicks(), total))
                    UpdateService::setProgress(self, {job->id, job->title, bytes, total, 1, false});
            }
        };
        auto writeData = [](char *data, size_t size, size_t count, void *opaque) -> size_t {
            auto *c = (DownloadCtx *)opaque;
            if (size && count > SIZE_MAX / size)
                return 0;
            size_t n = size * count;
            if (!c->out->write(data, n)) {
                c->writeFailed = true;
                return 0;
            }
            c->received += n;
            c->checkpoint();
            c->publish(c->received);
            return n;
        };
        auto headerData = [](char *data, size_t size, size_t count, void *opaque) -> size_t {
            auto *c = (DownloadCtx *)opaque;
            const std::string line(data, size * count);
            static const char name[] = "content-range:";
            size_t i = 0;
            while (name[i] && i < line.size() && std::tolower((unsigned char)line[i]) == name[i])
                ++i;
            const size_t slash = line.find('/');
            if (!name[i] && slash != std::string::npos)
                c->serverSize = std::strtoull(line.c_str() + slash + 1, nullptr, 10);
            return size * count;
        };
        auto progressData = [](void *opaque, curl_off_t dltotal, curl_off_t dlnow, curl_off_t,
                               curl_off_t) -> int {
            auto *c = (DownloadCtx *)opaque;
            bool pause = c->self->pauseRequested.load(std::memory_order_relaxed) ||
                         c->self->manualPauseRequested.load(std::memory_order_relaxed) ||
                         (c->job->automatic && c->self->automaticHeld.load());
            if (dltotal > 0) {
                c->total = c->offset + (uint64_t)dltotal;
                uint64_t received = c->offset + (uint64_t)std::max<curl_off_t>(0, dlnow);
                c->publish(received);
            }
            return pause ? 1 : 0;
        };
        self->attemptProgress = false;
        uint64_t initialOffset = fileSize(path);
        SDL_LockMutex(self->mutex);
        self->downloadActive = true;
        self->downloadPaused = false;
        self->progress = {job.id, job.title, initialOffset, 0, 1, false};
        bool pauseBeforeStart = self->pauseRequested || self->manualPauseRequested;
        SDL_UnlockMutex(self->mutex);
        if (pauseBeforeStart) {
            bool saved = saveResumeState(job);
            SDL_LockMutex(self->mutex);
            self->downloadActive = false;
            self->downloadPaused = saved;
            self->pauseSaveFailed = !saved;
            SDL_CondBroadcast(self->cond);
            SDL_UnlockMutex(self->mutex);
            return -1;
        }
        for (int attempt = 0; attempt < 2; attempt++) {
            uint64_t offset = attempt ? 0 : initialOffset;
            if (attempt)
                std::remove(path.c_str());
            BigFile out;
            if (!out.open(path, offset ? BigFile::appending : BigFile::writing))
                break;
            DownloadCtx ctx{self, &out, &job, offset, offset, 0, false};
            CURL *curl = curl_easy_init();
            if (!curl) {
                break;
            }
            std::vector<char> caBundle;
            if (!setCurlCaBundle(curl, caBundle)) {
                startupMark("update.ca_bundle.failed", job.id.c_str());
                curl_easy_cleanup(curl);
                break;
            }
            curl_easy_setopt(curl, CURLOPT_URL, job.url.c_str());
            curl_easy_setopt(curl, CURLOPT_USERAGENT, "HorizonDash/" HORIZON_VERSION);
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 0L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
            curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
            curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
            curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
            CURLcode writeFnResult = curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +writeData);
            CURLcode writeDataResult = curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
            curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, +headerData);
            curl_easy_setopt(curl, CURLOPT_HEADERDATA, &ctx);
            curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
            CURLcode progressFnResult =
                curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, +progressData);
            curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &ctx);
            if (writeFnResult != CURLE_OK || writeDataResult != CURLE_OK ||
                progressFnResult != CURLE_OK) {
                startupMark("update.callback.setup_failed", job.id.c_str());
                curl_easy_cleanup(curl);
                break;
            }
            if (offset)
                curl_easy_setopt(curl, CURLOPT_RESUME_FROM_LARGE, (curl_off_t)offset);
            CURLcode result = curl_easy_perform(curl);
            long httpCode = 0;
            curl_off_t contentLength = -1;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
            curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &contentLength);
            if (contentLength > 0)
                ctx.total = ctx.offset + (uint64_t)contentLength;
            SDL_LockMutex(self->mutex);
            bool paused = self->pauseRequested || self->manualPauseRequested;
            SDL_UnlockMutex(self->mutex);
            if (!out.close())
                ctx.writeFailed = true;
            char detail[224];
            std::snprintf(
                detail, sizeof(detail),
                "id=%s curl=%d (%s) http=%ld offset=%llu received=%llu total=%llu pause=%d write_error=%d",
                job.id.c_str(), (int)result, curl_easy_strerror(result), httpCode,
                (unsigned long long)offset, (unsigned long long)ctx.received,
                (unsigned long long)ctx.total, paused ? 1 : 0, ctx.writeFailed ? 1 : 0);
            startupMark("update.download.result", detail);
            curl_easy_cleanup(curl);
            if (paused && result == CURLE_ABORTED_BY_CALLBACK) {
                bool saved = saveResumeState(job);
                SDL_LockMutex(self->mutex);
                self->downloadActive = false;
                self->downloadPaused = saved;
                self->pauseSaveFailed = !saved;
                SDL_CondBroadcast(self->cond);
                SDL_UnlockMutex(self->mutex);
                return -1;
            }
            if (ctx.received >= offset + progressBytes)
                self->attemptProgress = true;
            // Файл уже скачан целиком: докачивать нечего.
            if (!ctx.writeFailed && offset > 0 && httpCode == 416 && ctx.serverSize == offset) {
                SDL_LockMutex(self->mutex);
                self->downloadActive = false;
                const bool cancelRequested = self->cancelId == job.id;
                SDL_CondBroadcast(self->cond);
                SDL_UnlockMutex(self->mutex);
                return cancelRequested ? -1 : 1;
            }
            // Сервер не принял докачку. Начинаем файл заново, иначе попытки не закончатся.
            if (!ctx.writeFailed && offset > 0 && (result == CURLE_RANGE_ERROR || httpCode == 416))
                continue;
            // Сеть может быть еще не готова после запуска системы. Сохраняем
            // частичный файл и задание для повторной попытки.
            bool temporaryError =
                result == CURLE_COULDNT_RESOLVE_HOST || result == CURLE_COULDNT_CONNECT ||
                result == CURLE_OPERATION_TIMEDOUT || result == CURLE_RECV_ERROR ||
                result == CURLE_SEND_ERROR || result == CURLE_PARTIAL_FILE ||
                result == CURLE_GOT_NOTHING || result == CURLE_ABORTED_BY_CALLBACK || httpCode == 429 || httpCode >= 500;
            if (!ctx.writeFailed && temporaryError && saveResumeState(job)) {
                SDL_LockMutex(self->mutex);
                self->downloadActive = false;
                SDL_CondBroadcast(self->cond);
                SDL_UnlockMutex(self->mutex);
                return -2;
            }
            bool ok = result == CURLE_OK && !ctx.writeFailed &&
                      (httpCode == 200 || httpCode == 206) &&
                      (ctx.total == 0 || ctx.received >= ctx.total);
            if (ok) {
                SDL_LockMutex(self->mutex);
                self->downloadActive = false;
                // Отмена могла прийти вместе с последним блоком: устанавливать уже нельзя.
                const bool cancelRequested = self->cancelId == job.id;
                if (self->manualPauseId == job.id && !cancelRequested) {
                    self->manualPauseRequested = false;
                    self->manualPauseId.clear();
                }
                SDL_CondBroadcast(self->cond);
                SDL_UnlockMutex(self->mutex);
                return cancelRequested ? -1 : 1;
            }
            break;
        }
        SDL_LockMutex(self->mutex);
        self->downloadActive = false;
        SDL_CondBroadcast(self->cond);
        SDL_UnlockMutex(self->mutex);
        // Не удаляем частичный файл при ошибке сети или отказе сервера продолжить загрузку.
        return 0;
#else
        self->attemptProgress = false;
        return testDownload ? testDownload(job, path, self) : 0;
#endif
    }
#ifdef __vita__
    // Выполняет одну операцию системного установщика и ждет результата.
    // Установка и удаление идут из разных потоков, поэтому пускаем их по очереди.
    template <class Start> static bool runPromoter(Start start) {
        static std::mutex promoterMutex;
        std::lock_guard<std::mutex> lock(promoterMutex);
        uint32_t pafArgs[] = {0x400000, 0xEA60, 0x40000, 0, 0};
        uint32_t optStorage[0x100]{};
        optStorage[0] = 0;
        optStorage[1] = (uint32_t)optStorage;
        SceSysmoduleOpt *opt = (SceSysmoduleOpt *)optStorage;
        SceSysmoduleOpt unloadOpt{};
        if (sceSysmoduleLoadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, sizeof(pafArgs),
                                                  pafArgs, opt) < 0)
            return false;
        if (sceSysmoduleLoadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL) < 0) {
            sceSysmoduleUnloadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, 0, nullptr,
                                                    &unloadOpt);
            return false;
        }
        if (scePromoterUtilityInit() < 0) {
            sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
            sceSysmoduleUnloadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, 0, nullptr,
                                                    &unloadOpt);
            return false;
        }
        int r = start();
        bool done = false, success = false;
        if (r >= 0)
            for (int i = 0; i < 1800 && !done; i++) {
                int state = 1;
                if (scePromoterUtilityGetState(&state) < 0)
                    break;
                if (state == 0) {
                    int result = -1;
                    if (scePromoterUtilityGetResult(&result) >= 0)
                        success = result == 0;
                    done = true;
                } else
                    SDL_Delay(100);
            }
        scePromoterUtilityExit();
        sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
        sceSysmoduleUnloadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, 0, nullptr, &unloadOpt);
        return done && success;
    }
#endif
    // Ставит распакованный пакет, если его Title ID совпадает с ожидаемым.
    static bool promoteFolder(const std::string &folder, const std::string &expectedId) {
#ifdef __vita__
        auto values = sfo(folder + "/sce_sys/param.sfo");
        if (values.empty())
            values = sfo(folder + "/param.sfo");
        auto tid = values.find("TITLE_ID");
        if (tid == values.end())
            return false;
        std::string packageId = tid->second;
        for (char &c : packageId)
            if (c >= 'a' && c <= 'z')
                c -= 32;
        if (packageId != expectedId || !makePackageHead(folder))
            return false;
        return runPromoter([&] { return scePromoterUtilityPromotePkg(folder.c_str(), 0); });
#else
        // На Mac вместо установщика копируем сведения о приложении.
        const std::string target = "build/app/" + expectedId + "/sce_sys";
        std::error_code error;
        std::filesystem::create_directories(target, error);
        return std::filesystem::copy_file(folder + "/sce_sys/param.sfo", target + "/param.sfo",
                                          std::filesystem::copy_options::overwrite_existing, error);
#endif
    }
    // Передает распакованный пакет системному установщику Vita и ожидает результат.
    static bool install(const UpdateJob &job, const std::string &folder, UpdateService *self) {
        PerformanceScope perfScope("update.install");
#ifdef __vita__
        setProgress(self, {job.id, job.title, 0, 0, 2, job.packageInstall});
        return promoteFolder(folder, job.packageId);
#else
        (void)self;
        return testInstall && testInstall(job, folder);
#endif
    }
    // Проверяет, что игровые данные будут распакованы в разрешенный каталог.
    static bool validGamePath(const std::string &path, const std::string &id) {
        if (path.rfind("ux0:data/", 0) == 0) {
            std::string rest = path.substr(9);
            return rest.empty() || safeZipPath(rest);
        }
        std::string app = "ux0:app/" + id + "/";
        return validId(id) && path.rfind(app, 0) == 0 &&
               (path.size() == app.size() || safeZipPath(path.substr(app.size())));
    }
    // Последовательно загружает VPK и игровые данные, распаковывает их и запускает установку.
    static int runStoreJob(UpdateJob &job, UpdateService *self) {
        PerformanceScope perfScope("store.install_job");
        std::string base = root() + "/" + job.id, vpk = base + ".vpk", part = base + ".part",
                    data = base + ".data.zip", dataPart = base + ".data.part",
                    folder = base + ".extract";
        if (!job.gameUrl.empty() && !validGamePath(job.gamePath, job.packageId))
            return 0;
        const bool appInstalled = job.stage == 2;
        if (job.stage == 0) {
            int result = download(job, part, self);
            if (result <= 0)
                return result;
            std::remove(vpk.c_str());
            if (std::rename(part.c_str(), vpk.c_str()) != 0)
                return 0;
        } else if (!appInstalled && !fileSize(vpk))
            return 0;
        // При повторе используем уже скачанный архив, если он сохранился.
        if (!job.gameUrl.empty() && !(appInstalled && fileSize(data))) {
            if (!appInstalled)
                job.stage = 1;
            job.url = job.gameUrl;
            // Сохраняем переход к Game Data до первого сетевого блока.
            if (!saveResumeState(job))
                return 0;
            self->setActiveJob(job);
            int result = download(job, dataPart, self);
            if (result <= 0)
                return result;
            std::remove(data.c_str());
            if (std::rename(dataPart.c_str(), data.c_str()) != 0)
                return 0;
        }
        // Не восстанавливаем скачивание как незавершенное во время установки.
        removeResumeState();
        self->setActiveJob({});
        if (!appInstalled) {
            setProgress(self, {job.id, job.title, 0, 0, 2, true});
            removeTree(folder);
            bool ok = zipExtractAll(vpk, folder) && install(job, folder, self);
            removeTree(folder);
            if (!ok)
                return 0;
        }
        std::remove(part.c_str());
        if (!job.gameUrl.empty()) {
            self->markIncomplete(job);
            setProgress(self, {job.id, job.title, 0, 0, 5, true});
            bool writeFailed = false;
            if (!extractGameFiles(data, job.gamePath, &writeFailed)) {
                // Поврежденный архив бесполезен: следующее нажатие скачает его заново.
                if (!writeFailed)
                    std::remove(data.c_str());
                startupMark("store.game_data.incomplete", job.packageId.c_str());
                // Приложение установлено. Вместо «Открыть» останется «Установить».
                return 1;
            }
            removeInstalledArchive(data);
        }
        self->clearIncomplete(job.packageId);
        return 1;
    }
    // Рабочий поток последовательно обрабатывает очередь и публикует результаты для интерфейса.
    static int run(void *data) {
        auto *self = (UpdateService *)data;
        for (;;) {
            SDL_LockMutex(self->mutex);
            while (!self->stop) {
                if (self->queue.empty() || self->pauseRequested) {
                    SDL_CondWait(self->cond, self->mutex);
                    continue;
                }
                Uint32 wait = 60000;
                if (self->nextReadyJob(SDL_GetTicks(), &wait) >= 0)
                    break;
                SDL_CondWaitTimeout(self->cond, self->mutex, wait);
            }
            if (self->stop) {
                SDL_UnlockMutex(self->mutex);
                break;
            }
            self->active = true;
            SDL_UnlockMutex(self->mutex);
#ifdef __vita__
            bool powerLocked =
                sceKernelPowerLock(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND) >= 0;
#endif
            for (;;) {
                SDL_LockMutex(self->mutex);
                int next = self->nextReadyJob(SDL_GetTicks());
                if (self->stop || next < 0 || self->pauseRequested) {
                    SDL_CondBroadcast(self->cond);
                    SDL_UnlockMutex(self->mutex);
                    break;
                }
                UpdateJob job = self->queue[next];
                self->queue.erase(self->queue.begin() + next);
                job.retryAt = 0;
                self->activeJob = job;
                self->persistQueue();
                SDL_UnlockMutex(self->mutex);
                // При возобновлении сначала переносим состояние в активный журнал.
                if (fileSize(pausedPath(job.id))) {
                    if (!saveResumeState(job)) {
                        SDL_LockMutex(self->mutex);
                        self->manuallyPaused.push_back(job);
                        self->activeJob = {};
                        self->persistQueue();
                        SDL_UnlockMutex(self->mutex);
                        continue;
                    }
                    removePausedState(job.id);
                }
                if (job.storeInstall) {
                    makeDirectories(root());
                    int result = runStoreJob(job, self);
                    if (result == 0)
                        removeResumeState();
                    SDL_LockMutex(self->mutex);
                    if (result <= 0 && self->finishCancelled(job)) {
                        SDL_UnlockMutex(self->mutex);
                        continue;
                    }
                    if (result < 0) {
                        if (result == -1 && self->parkManualJob(job)) {
                            SDL_CondBroadcast(self->cond);
                            SDL_UnlockMutex(self->mutex);
                            continue;
                        }
                        if (result == -2) {
                            self->scheduleRetry(job);
                            SDL_CondBroadcast(self->cond);
                            SDL_UnlockMutex(self->mutex);
                            continue;
                        }
                        self->queue.insert(self->queue.begin(), job);
                        self->activeJob = {};
                        self->persistQueue();
                        SDL_CondBroadcast(self->cond);
                        SDL_UnlockMutex(self->mutex);
                        break;
                    }
                    self->activeJob = {};
                    self->persistQueue();
                    self->completed.push_back({job.id, result > 0});
                    if (self->queue.empty())
                        self->progress = {};
                    SDL_UnlockMutex(self->mutex);
                    continue;
                }
                // Версия входит в имя, чтобы не смешивать файлы разных выпусков.
                std::string base = job.packageInstall ? root() + "/" + job.id
                                                      : updateBase(job.id, job.version),
                            part = base + ".part",
                            vpk = job.localPath.empty() ? base + ".vpk" : job.localPath,
                            folder = base + ".extract";
                makeDirectories(root());
                if (!job.packageInstall)
                    removeStaleUpdates(job.id, job.version);
                int downloadResult = job.localPath.empty() ? download(job, part, self) : 1;
                if (downloadResult <= 0) {
                    SDL_LockMutex(self->mutex);
                    bool wasCancelled = self->finishCancelled(job);
                    SDL_UnlockMutex(self->mutex);
                    if (wasCancelled)
                        continue;
                }
                if (downloadResult < 0) {
                    SDL_LockMutex(self->mutex);
                    if (downloadResult == -1 && self->parkManualJob(job)) {
                        SDL_CondBroadcast(self->cond);
                        SDL_UnlockMutex(self->mutex);
                        continue;
                    }
                    if (downloadResult == -2 && job.automatic && self->automaticHeld) {
                        // Скачанная часть остается на карте, на зарядке задание появится снова.
                        self->activeJob = {};
                        self->progress = {};
                        removeResumeState();
                        self->persistQueue();
                        SDL_CondBroadcast(self->cond);
                        SDL_UnlockMutex(self->mutex);
                        continue;
                    }
                    if (downloadResult == -2) {
                        self->scheduleRetry(job);
                        SDL_CondBroadcast(self->cond);
                        SDL_UnlockMutex(self->mutex);
                        continue;
                    }
                    self->queue.insert(self->queue.begin(), job);
                    self->activeJob = {};
                    self->persistQueue();
                    SDL_CondBroadcast(self->cond);
                    SDL_UnlockMutex(self->mutex);
                    break;
                }
                bool ok = downloadResult > 0;
                if (ok && job.localPath.empty()) {
                    std::remove(vpk.c_str());
                    ok = std::rename(part.c_str(), vpk.c_str()) == 0;
                }
                // Файл готов либо загрузка окончательно не удалась: восстанавливать ее не нужно.
                removeResumeState();
                self->setActiveJob({});
                if (job.id == selfTitleId) {
                    ok = ok && saveSelfPackage(vpk, job.version);
                    if (!ok)
                        std::remove(vpk.c_str());
                    SDL_LockMutex(self->mutex);
                    self->completed.push_back({job.id, ok});
                    self->progress = {};
                    SDL_UnlockMutex(self->mutex);
                    continue;
                }
                if (ok && ((job.localPath.empty() && !job.autoInstall) ||
                           (job.automatic && self->installHeld))) {
                    // Файл остается на карте и ждет установки.
                    setProgress(self, {job.id, job.title, fileSize(vpk), fileSize(vpk), 4, false});
                    continue;
                }
                if (ok)
                    setProgress(self, {job.id, job.title, 0, 0, 2, job.packageInstall});
                removeTree(folder);
                ok = ok && zipExtractAll(vpk, folder) && install(job, folder, self);
                removeTree(folder);
                // Непригодный файл удаляем, чтобы следующая попытка скачала его заново.
                if (!ok && !job.packageInstall)
                    std::remove(vpk.c_str());
                if (ok) {
                    if (!job.packageInstall || job.localPath.empty())
                        removeInstalledArchive(vpk);
                    std::remove(part.c_str());
                }
                SDL_LockMutex(self->mutex);
                if (!job.packageInstall) {
                    if (ok)
                        self->installedVersions[job.id] = job.version;
                    else
                        self->failedUpdates.insert(job.id + "\t" + job.version);
                }
                if (ok && job.packageInstall && !job.localPath.empty())
                    self->installedPackages[job.id] = job.localPath;
                self->completed.push_back({job.id, ok});
                if (!ok && self->queue.empty())
                    self->progress = {job.id, job.title, 0, 0, 3, job.packageInstall};
                else if (ok && self->queue.empty())
                    self->progress = {};
                SDL_UnlockMutex(self->mutex);
            }
#ifdef __vita__
            if (powerLocked)
                sceKernelPowerUnlock(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
#endif
            // Подтверждаем остановку только после выхода из обработки задания
            // и освобождения блокировки питания.
            SDL_LockMutex(self->mutex);
            self->active = false;
            SDL_CondBroadcast(self->cond);
            SDL_UnlockMutex(self->mutex);
        }
        return 0;
    }
    static std::vector<std::string> stateFiles(const std::string &directory) {
        std::vector<std::string> files;
#ifdef __vita__
        SceUID dir = sceIoDopen(directory.c_str());
        if (dir >= 0) {
            SceIoDirent entry{};
            while (sceIoDread(dir, &entry) > 0) {
                std::string name = entry.d_name;
                if (name.size() > 4 && name.substr(name.size() - 4) == ".tsv")
                    files.push_back(directory + "/" + name);
                std::memset(&entry, 0, sizeof entry);
            }
            sceIoDclose(dir);
        }
#else
        std::error_code ec;
        if (std::filesystem::exists(directory, ec))
            for (const auto &entry : std::filesystem::directory_iterator(directory, ec))
                if (entry.path().extension() == ".tsv")
                    files.push_back(entry.path().string());
#endif
        return files;
    }
    bool start() {
        takeBack();
        mutex = SDL_CreateMutex();
        cond = SDL_CreateCond();
        if (!mutex || !cond)
            return false;
        // Ручная пауза сохраняется между запусками, включая игровые данные.
        for (const auto &path : stateFiles(pausedDirectory())) {
            UpdateJob job;
            if (loadResumeState(job, path) && path == pausedPath(job.id))
                manuallyPaused.push_back(std::move(job));
        }
        for (const auto &path : stateFiles(incompleteDirectory())) {
            UpdateJob job;
            if (loadResumeState(job, path) && path == incompletePath(job.packageId))
                incomplete[job.packageId] = std::move(job);
        }
        {
            std::ifstream f = openState(declinedPath());
            std::string line;
            while (std::getline(f, line)) {
                size_t split = line.find('\t');
                if (split != std::string::npos && validId(line.substr(0, split)))
                    declinedUpdates[line.substr(0, split)] = line.substr(split + 1);
            }
        }
        restored = loadPendingJobs();
        thread = SDL_CreateThread(run, "update-queue", this);
        return thread != nullptr;
    }
    void restorePausedDownload() {
        if (!thread)
            return;
        SDL_LockMutex(mutex);
        size_t position = 0;
        for (auto &job : restored) {
            if (job.id == activeJob.id || containsJob(queue, job.id))
                continue;
            // Активный журнал новее оставшейся копии ручной паузы.
            manuallyPaused.erase(std::remove_if(manuallyPaused.begin(), manuallyPaused.end(),
                                                [&](const UpdateJob &p) { return p.id == job.id; }),
                                 manuallyPaused.end());
            removePausedState(job.id);
            // Файл мог быть скачан полностью до завершения прошлого запуска.
            std::string ready = updateBase(job.id, job.version) + ".vpk";
            if (!job.storeInstall && fileSize(ready))
                job.localPath = ready;
            startupMark("update.resume.restored", job.id.c_str());
            queue.insert(queue.begin() + position++, job);
        }
        restored.clear();
        persistQueue();
        SDL_CondSignal(cond);
        SDL_UnlockMutex(mutex);
    }
    // Убирает автоматические задания без зарядки. Активную загрузку прервет ее сетевой поток.
    void holdAutomatic(bool download, bool install) {
        if (!mutex || (automaticHeld == download && installHeld == install))
            return;
        automaticHeld = download;
        installHeld = install;
        SDL_LockMutex(mutex);
        for (auto *jobs : {&restored, &queue})
            jobs->erase(std::remove_if(jobs->begin(), jobs->end(),
                                       [&](const UpdateJob &job) {
                                           return job.automatic &&
                                                  (job.localPath.empty() ? download : install);
                                       }),
                        jobs->end());
        persistQueue();
        SDL_CondBroadcast(cond);
        SDL_UnlockMutex(mutex);
    }
    bool isManuallyPaused(const std::string &id) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        bool found = std::any_of(manuallyPaused.begin(), manuallyPaused.end(),
                                 [&](const UpdateJob &job) { return job.id == id; });
        SDL_UnlockMutex(mutex);
        return found;
    }
    std::vector<UpdateJob> pausedStoreJobs() {
        std::vector<UpdateJob> jobs;
        if (!mutex)
            return jobs;
        SDL_LockMutex(mutex);
        for (const auto &job : manuallyPaused)
            if (job.storeInstall)
                jobs.push_back(job);
        SDL_UnlockMutex(mutex);
        return jobs;
    }
    // Приостанавливает выбранную загрузку; остальные задания могут продолжаться.
    bool pauseDownload(const std::string &id) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        if (progress.id == id && progress.phase == 1 && downloadActive) {
            manualPauseId = id;
            manualPauseRequested = true;
            SDL_UnlockMutex(mutex);
            return true;
        }
        // Задание ждет повтора: сетевого потока у него нет, переносим его сразу.
        auto it = std::find_if(queue.begin(), queue.end(),
                               [&](const UpdateJob &job) { return job.id == id; });
        if (it != queue.end() && it->retryAt) {
            UpdateJob job = *it;
            job.retryAt = 0;
            job.failures = 0;
            makeDirectories(pausedDirectory());
            if (saveResumeState(job, pausedPath(id))) {
                queue.erase(it);
                manuallyPaused.push_back(job);
                if (progress.id == id)
                    progress = {};
                UpdateJob resume;
                if (loadResumeState(resume) && resume.id == id)
                    removeResumeState();
                persistQueue();
                SDL_UnlockMutex(mutex);
                return true;
            }
        }
        SDL_UnlockMutex(mutex);
        return false;
    }
    // Убирает остатки загрузок удаленного приложения: его обновления и докачку игровых данных.
    // Иначе отложенное обновление поставило бы приложение заново.
    void forget(const std::string &id) {
        if (!mutex)
            return;
        SDL_LockMutex(mutex);
        std::vector<UpdateJob> dataJobs;
        for (auto *jobs : {&restored, &manuallyPaused, &queue})
            for (auto it = jobs->begin(); it != jobs->end();) {
                const bool data = it->storeInstall && it->packageId == id && it->stage == 2;
                if (data && !containsJob(dataJobs, it->id))
                    dataJobs.push_back(*it);
                it = data || it->id == id ? jobs->erase(it) : it + 1;
            }
        if (declinedUpdates.erase(id))
            saveDeclined();
        UpdateJob resume;
        if (loadResumeState(resume) && resume.id == id)
            removeResumeState();
        persistQueue();
        for (const auto &job : dataJobs)
            dropJob(job);
        SDL_UnlockMutex(mutex);
        removePausedState(id);
        if (isIncomplete(id))
            removeInstalledArchive(root() + "/" + storeJobId(id) + ".data.zip");
        clearIncomplete(id);
        removeStaleUpdates(id, {});
    }
    bool resumeDownload(const std::string &id) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        auto it = std::find_if(manuallyPaused.begin(), manuallyPaused.end(),
                               [&](const UpdateJob &job) { return job.id == id; });
        if (it == manuallyPaused.end()) {
            SDL_UnlockMutex(mutex);
            return false;
        }
        queue.push_back(*it);
        manuallyPaused.erase(it);
        persistQueue();
        SDL_CondSignal(cond);
        SDL_UnlockMutex(mutex);
        return true;
    }
    static std::string updateBase(const std::string &id, const std::string &version) {
        char suffix[12];
        std::snprintf(suffix, sizeof suffix, "-%08x", (unsigned)hashstr(version));
        return root() + "/" + id + suffix;
    }
    bool hasDownloadedUpdate(const App &a) const {
        return validId(a.id) && !a.latestVersion.empty() &&
               fileSize(updateBase(a.id, a.latestVersion) + ".vpk") > 0;
    }
    // Удаляет файлы других версий приложения, включая имена без версии из прошлых выпусков.
    static void removeStaleUpdates(const std::string &id, const std::string &version) {
        std::string keep = updateBase(id, version).substr(root().size() + 1);
        std::vector<std::string> stale;
        auto check = [&](const std::string &name) {
            if (name.compare(0, id.size(), id) != 0 || name.compare(0, keep.size(), keep) == 0)
                return;
            if (name.size() == id.size() || name[id.size()] == '.' || name[id.size()] == '-')
                stale.push_back(root() + "/" + name);
        };
#ifdef __vita__
        SceUID dir = sceIoDopen(root().c_str());
        if (dir >= 0) {
            SceIoDirent entry{};
            while (sceIoDread(dir, &entry) > 0) {
                check(entry.d_name);
                std::memset(&entry, 0, sizeof entry);
            }
            sceIoDclose(dir);
        }
#else
        std::error_code ec;
        for (const auto &entry : std::filesystem::directory_iterator(root(), ec))
            check(entry.path().filename().string());
#endif
        for (const auto &path : stale)
            removeTree(path);
    }
    // Автоматическая очередь не повторяет выпуск, который не удалось установить в этом запуске
    // или который пользователь отменил.
    bool hasFailedUpdate(const App &a) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        auto declined = declinedUpdates.find(a.id);
        bool failed = failedUpdates.count(a.id + "\t" + a.latestVersion) != 0 ||
                      (declined != declinedUpdates.end() && declined->second == a.latestVersion);
        SDL_UnlockMutex(mutex);
        return failed;
    }
    // Добавляет обновление приложения в очередь, учитывая режим автоматической установки.
    bool enqueue(const App &a, bool autoInstall = true, bool automatic = false) {
        if (!hasAvailableUpdate(a) || !thread)
            return false;
        std::string cached = updateBase(a.id, a.latestVersion) + ".vpk";
        bool haveCached = fileSize(cached) > 0;
        if (!haveCached && a.latestVpkUrl.empty())
            return false;
        SDL_LockMutex(mutex);
        for (const auto &j : manuallyPaused)
            if (j.id == a.id) {
                SDL_UnlockMutex(mutex);
                return true;
            }
        if (progress.id == a.id && active) {
            SDL_UnlockMutex(mutex);
            return true;
        }
        for (auto &j : queue)
            if (j.id == a.id) {
                // Пользователь сам запросил обновление: зарядки оно больше не ждет.
                if (!automatic && j.automatic) {
                    j.automatic = false;
                    j.autoInstall = j.autoInstall || autoInstall;
                    persistQueue();
                }
                SDL_UnlockMutex(mutex);
                return true;
            }
        if (declinedUpdates.erase(a.id))
            saveDeclined();
        queue.push_back({a.id, a.title, a.latestVpkUrl, a.latestVersion, a.id,
                         haveCached ? cached : "", autoInstall, false});
        queue.back().automatic = automatic;
        persistQueue();
        SDL_CondSignal(cond);
        SDL_UnlockMutex(mutex);
        return true;
    }
    static std::string storeJobId(const std::string &id) {
        return vpkSyntheticId("store:" + id);
    }
    static std::string storePackagePath(const std::string &id) {
        return root() + "/" + storeJobId(id) + ".vpk";
    }
    // Создает задание магазина с адресами VPK и игровых данных.
    bool enqueueStore(const StoreRelease &r) {
        if (!validId(r.id) || r.downloadUrl.rfind("https://", 0) != 0 || !thread ||
            (r.gameFilesBytes && !r.gameFilesUrl.size()))
            return false;
        if (!r.gameFilesUrl.empty() && !validGamePath(r.gameFilesPath, r.id))
            return false;
        std::string id = storeJobId(r.id);
        SDL_LockMutex(mutex);
        for (const auto &j : manuallyPaused)
            if (j.id == id) {
                SDL_UnlockMutex(mutex);
                return true;
            }
        if (progress.id == id && active) {
            SDL_UnlockMutex(mutex);
            return true;
        }
        for (const auto &j : queue)
            if (j.id == id) {
                SDL_UnlockMutex(mutex);
                return true;
            }
        UpdateJob job{id, r.title, r.downloadUrl, r.version, r.id, "", true, true};
        job.gameUrl = r.gameFilesUrl;
        job.gamePath = r.gameFilesPath;
        job.storeInstall = true;
        queue.push_back(std::move(job));
        persistQueue();
        SDL_CondSignal(cond);
        SDL_UnlockMutex(mutex);
        return true;
    }
    // Ставит локальный VPK в очередь установки.
    bool enqueuePackage(const App &a) {
        if (!a.isVpk || a.packagePath.empty() || !validId(a.packageTitleId) || !thread)
            return false;
        SDL_LockMutex(mutex);
        if (progress.id == a.id && active) {
            SDL_UnlockMutex(mutex);
            return true;
        }
        for (const auto &j : queue)
            if (j.id == a.id) {
                SDL_UnlockMutex(mutex);
                return true;
            }
        queue.push_back({a.id, a.title, "", "", a.packageTitleId, a.packagePath, true, true});
        SDL_CondSignal(cond);
        SDL_UnlockMutex(mutex);
        return true;
    }
    UpdateProgress snapshot() {
        if (!mutex)
            return {};
        SDL_LockMutex(mutex);
        UpdateProgress p = progress;
        SDL_UnlockMutex(mutex);
        return p;
    }
    bool installing() {
        UpdateProgress p = snapshot();
        return p.phase == 2 || p.phase == 5;
    }
    // Останавливает загрузку перед запуском игры. Установка должна завершиться до передачи управления.
    // Без limitMs ждет остановки загрузки сколько нужно. С ним возвращает false по истечении
    // времени: пауза уже запрошена, загрузка остановится сама.
    bool pauseForLaunch(Uint32 limitMs = 0) {
        const Uint32 waitFrom = SDL_GetTicks();
        if (!mutex)
            return true;
        SDL_LockMutex(mutex);
        if (progress.phase == 2 || progress.phase == 5) {
            SDL_UnlockMutex(mutex);
            return false;
        }
        pauseRequested = true;
        pauseSaveFailed = false;
        if (cond)
            SDL_CondBroadcast(cond);
        // Сигнал о закрытии файла приходит раньше, чем поток отпускает
        // блокировку питания. Ждем полного завершения его работы.
        while (active && progress.phase != 2 && progress.phase != 5) {
            if (!limitMs) {
                SDL_CondWait(cond, mutex);
                continue;
            }
            const Uint32 passed = SDL_GetTicks() - waitFrom;
            if (passed >= limitMs)
                break;
            SDL_CondWaitTimeout(cond, mutex, limitMs - passed);
        }
        // Сохраняем всю очередь: после запуска игры процесс завершается.
        bool ok = persistQueue() && !pauseSaveFailed && !active && progress.phase != 2 &&
                  progress.phase != 5;
        SDL_UnlockMutex(mutex);
        return ok;
    }
    // Возобновляет работу очереди, если запуск игры не удался.
    void resumeAfterLaunchFailure() {
        if (!mutex)
            return;
        SDL_LockMutex(mutex);
        pauseRequested = false;
        downloadPaused = false;
        pauseSaveFailed = false;
        if (cond)
            SDL_CondBroadcast(cond);
        SDL_UnlockMutex(mutex);
    }
    // Все незавершенные задания: текущее, очередь по порядку, затем поставленные на паузу.
    std::vector<DownloadTask> tasks() {
        std::vector<DownloadTask> out;
        if (!mutex)
            return out;
        SDL_LockMutex(mutex);
        if (active && (progress.phase == 1 || progress.phase == 2 || progress.phase == 5)) {
            const bool loading = progress.phase == 1;
            out.push_back({progress.id, progress.title,
                           loading               ? DownloadTask::downloading
                           : progress.phase == 2 ? DownloadTask::installing
                                                 : DownloadTask::unpacking,
                           progress.received, progress.total, loading && downloadActive,
                           loading && downloadActive});
        }
        auto add = [&](const UpdateJob &job, DownloadTask::State state, bool canPause) {
            if (std::none_of(out.begin(), out.end(),
                             [&](const DownloadTask &task) { return task.id == job.id; }))
                out.push_back({job.id, job.title, state, 0, 0, canPause, true});
        };
        for (const auto &job : queue)
            add(job, DownloadTask::waiting, job.retryAt != 0);
        for (const auto &job : restored)
            add(job, DownloadTask::waiting, false);
        for (const auto &job : manuallyPaused)
            add(job, DownloadTask::paused, false);
        SDL_UnlockMutex(mutex);
        return out;
    }
    // Отпечаток видимого состояния очереди. Если он не изменился, экран можно не перерисовывать.
    // working сообщает, что сейчас идет загрузка или установка и на экране есть анимация.
    size_t uiState(bool &working) {
        working = false;
        if (!mutex)
            return 0;
        SDL_LockMutex(mutex);
        working = active && (progress.phase == 1 || progress.phase == 2 || progress.phase == 5);
        std::string state = progress.id + ' ' + std::to_string(progress.phase) + (active ? "+" : "-");
        for (const auto &job : queue)
            state += '\n' + job.id;
        for (const auto &job : restored)
            state += '\n' + job.id;
        state += "\n|";
        for (const auto &job : manuallyPaused)
            state += '\n' + job.id;
        SDL_UnlockMutex(mutex);
        return std::hash<std::string>{}(state);
    }
    bool busy() {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        bool b = active || !queue.empty();
        SDL_UnlockMutex(mutex);
        return b;
    }
    bool isQueued(const std::string &id) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        bool b = progress.id == id && active;
        for (const auto &j : queue)
            if (j.id == id)
                b = true;
        SDL_UnlockMutex(mutex);
        return b;
    }
    std::string takeInstalledPackage(const std::string &id) {
        if (!mutex)
            return {};
        SDL_LockMutex(mutex);
        auto it = installedPackages.find(id);
        std::string path;
        if (it != installedPackages.end()) {
            path = it->second;
            installedPackages.erase(it);
        }
        SDL_UnlockMutex(mutex);
        return path;
    }
    // Возвращает версию, которая была установлена заданием.
    std::string takeInstalledVersion(const std::string &id) {
        if (!mutex)
            return {};
        SDL_LockMutex(mutex);
        std::string version = std::move(installedVersions[id]);
        installedVersions.erase(id);
        SDL_UnlockMutex(mutex);
        return version;
    }
    // Передает завершенные задания интерфейсу и очищает список результатов.
    bool takeCompleted(std::vector<std::pair<std::string, bool>> &out) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        if (completed.empty()) {
            SDL_UnlockMutex(mutex);
            return false;
        }
        out.swap(completed);
        SDL_UnlockMutex(mutex);
        return true;
    }
    void clearFinishedProgress(const std::string &id) {
        if (!mutex)
            return;
        SDL_LockMutex(mutex);
        bool sameIdQueued = false;
        for (const auto &job : queue)
            if (job.id == id) {
                sameIdQueued = true;
                break;
            }
        if (progress.id == id && !sameIdQueued && (progress.phase == 2 || progress.phase == 3))
            progress = {};
        SDL_UnlockMutex(mutex);
    }
    // Останавливает рабочий поток перед освобождением ресурсов.
    void close() {
        if (thread) {
            SDL_LockMutex(mutex);
            pauseRequested = true;
            stop = true;
            SDL_CondBroadcast(cond);
            SDL_UnlockMutex(mutex);
            SDL_WaitThread(thread, nullptr);
        }
        if (cond)
            SDL_DestroyCond(cond);
        if (mutex)
            SDL_DestroyMutex(mutex);
    }
};
