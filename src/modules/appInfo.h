#pragma once

// Метаданные приложений и извлечение сведений из пакетов.

static bool validId(const std::string &id);
static bool replaceWithBackup(const std::string &path, const std::string &temporary);
static int appCategory(const App &app);

// Размер установленного приложения считаем вне потока интерфейса.
static uint64_t measureAppPath(const std::string &path, int depth = 0,
                               const std::atomic<bool> *abort = nullptr) {
    if (path.empty() || depth > 48 || (abort && abort->load()))
        return 0;
#ifdef __vita__
    SceIoStat st{};
    if (sceIoGetstat(path.c_str(), &st) < 0)
        return 0;
    if (SCE_S_ISREG(st.st_mode))
        return st.st_size > 0 ? (uint64_t)st.st_size : 0;
    if (!SCE_S_ISDIR(st.st_mode))
        return 0;
    SceUID dir = sceIoDopen(path.c_str());
    if (dir < 0)
        return 0;
    uint64_t total = 0;
    SceIoDirent entry{};
    while (sceIoDread(dir, &entry) > 0) {
        if (std::strcmp(entry.d_name, ".") && std::strcmp(entry.d_name, ".."))
            total += measureAppPath(path + "/" + entry.d_name, depth + 1, abort);
        std::memset(&entry, 0, sizeof(entry));
    }
    sceIoDclose(dir);
    return total;
#else
    std::error_code error;
    auto status = std::filesystem::symlink_status(path, error);
    if (error)
        return 0;
    if (std::filesystem::is_regular_file(status)) {
        auto size = std::filesystem::file_size(path, error);
        return error ? 0 : size;
    }
    if (!std::filesystem::is_directory(status))
        return 0;
    uint64_t total = 0;
    for (std::filesystem::directory_iterator it(path, error), end; !error && it != end;
         it.increment(error))
        total += measureAppPath(it->path().string(), depth + 1, abort);
    return total;
#endif
}
// Папка установленного приложения или файл пакета.
static std::string appRootPath(const App &app) {
    std::string path = app.isVpk ? app.packagePath : app.imageRoot;
    const std::string suffix = "/sce_sys/";
    if (path.size() >= suffix.size() &&
        path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0)
        path.erase(path.size() - suffix.size());
    else if (!path.empty() && path.back() == '/')
        path.pop_back();
    return path;
}
// Все, что занимает приложение: сама игра, обновление, дополнения и сохранения.
static std::vector<std::string> appDataPaths(const App &app) {
    std::vector<std::string> paths{appRootPath(app)};
#ifdef __vita__
    if (!app.isVpk && validId(app.id))
        for (const char *directory : {"ux0:patch/", "ux0:addcont/", "ux0:user/00/savedata/"})
            paths.push_back(directory + app.id);
#endif
    return paths;
}
struct AppSizeJob {
    std::vector<std::string> paths;
    std::atomic<bool> done{false};
    uint64_t bytes = 0;
};
static int measureAppWorker(void *data) {
    std::unique_ptr<std::shared_ptr<AppSizeJob>> owner((std::shared_ptr<AppSizeJob> *)data);
    auto job = *owner;
    for (const std::string &path : job->paths)
        job->bytes += measureAppPath(path);
    job->done.store(true);
    SDL_Event event{};
    event.type = SDL_USEREVENT;
    SDL_PushEvent(&event);
    return 0;
}
static std::shared_ptr<AppSizeJob> startAppSize(const App &app) {
    auto job = std::make_shared<AppSizeJob>();
    job->paths = appDataPaths(app);
    auto *owner = new std::shared_ptr<AppSizeJob>(job);
    SDL_Thread *thread = SDL_CreateThread(measureAppWorker, "app-size", owner);
    if (thread)
        SDL_DetachThread(thread);
    else {
        delete owner;
        job->done.store(true);
    }
    return job;
}

struct TrophyInfo {
    int unlocked = 0, total = 0;
    std::string lastName;
};
struct PlaySession {
    std::string appId;
    int64_t started = 0;
};
using PlayTimeMap = std::map<std::string, uint64_t>;

// Читает накопленное время игры в секундах по Title ID.
static PlayTimeMap readPlayTimes(const std::string &path) {
    PlayTimeMap result;
    std::ifstream f(path);
    if (!f) {
        f.clear();
        f.open(path + ".bak");
    }
    std::string id;
    uint64_t seconds = 0;
    while (f >> id >> seconds)
        if (validId(id) && seconds)
            result[id] = seconds;
    return result;
}
// Сохраняет накопленную статистику локально.
static bool savePlayTimes(const std::string &path, const PlayTimeMap &values) {
    std::string temp = path + ".tmp";
    {
        std::ofstream f(temp, std::ios::trunc);
        if (!f)
            return false;
        for (const auto &row : values)
            f << row.first << ' ' << row.second << '\n';
        f.flush();
        if (!f) {
            f.close();
            std::remove(temp.c_str());
            return false;
        }
    }
    return replaceWithBackup(path, temp);
}
// Читает отметку незавершенной игровой сессии.
static PlaySession readPlaySession(const std::string &path) {
    PlaySession s;
    std::ifstream f(path);
    if (f >> s.appId >> s.started && validId(s.appId) && s.started > 0)
        return s;
    return {};
}
// Запоминает начало сессии до передачи управления игре.
static bool savePlaySession(const std::string &path, const std::string &id) {
    if (path.empty() || !validId(id))
        return false;
    int64_t now = (int64_t)time(nullptr);
    if (now <= 0)
        return false;
    std::ofstream f(path, std::ios::trunc);
    if (!f)
        return false;
    f << id << ' ' << now << '\n';
    f.flush();
    return (bool)f;
}
// При возврате в лаунчер добавляет длительность сессии в статистику.
static void finishPlaySession(const std::string &sessionPath, const std::string &timePath,
                              PlayTimeMap &times) {
    PlaySession session = readPlaySession(sessionPath);
    std::remove(sessionPath.c_str());
    int64_t now = (int64_t)time(nullptr);
    if (session.started <= 0 || now <= session.started)
        return;
    uint64_t elapsed = (uint64_t)(now - session.started);
    if (elapsed > 24u * 60u * 60u)
        return;
    times[session.appId] += elapsed;
    savePlayTimes(timePath, times);
}
// Преобразует секунды в короткую подпись для карточки.
static std::string formatPlaytime(uint64_t seconds) {
    uint64_t minutes = std::max<uint64_t>(1, (seconds + 59) / 60), hours = minutes / 60;
    minutes %= 60;
    char b[64];
    if (russianUi) {
        if (hours)
            snprintf(b, sizeof b, "%llu ч %llu мин", (unsigned long long)hours,
                     (unsigned long long)minutes);
        else
            snprintf(b, sizeof b, "%llu мин", (unsigned long long)minutes);
    } else {
        if (hours)
            snprintf(b, sizeof b, "%lluh %llum", (unsigned long long)hours,
                     (unsigned long long)minutes);
        else
            snprintf(b, sizeof b, "%llum", (unsigned long long)minutes);
    }
    return b;
}

#ifdef __vita__
struct sqlite3;
struct sqlite3_stmt;
extern "C" {
int sqlite3_open_v2(const char *, sqlite3 **, int, const char *);
int sqlite3_close(sqlite3 *);
int sqlite3_prepare_v2(sqlite3 *, const char *, int, sqlite3_stmt **, const char **);
int sqlite3_bind_text(sqlite3_stmt *, int, const char *, int, void (*)(void *));
int sqlite3_step(sqlite3_stmt *);
const unsigned char *sqlite3_column_text(sqlite3_stmt *, int);
int sqlite3_column_int(sqlite3_stmt *, int);
int sqlite3_finalize(sqlite3_stmt *);
}
static void *trophySqlMalloc(int n) {
    return malloc((size_t)n);
}
static void *trophySqlRealloc(void *p, int n) {
    return realloc(p, (size_t)n);
}
static void trophySqlFree(void *p) {
    free(p);
}
static bool trophySqlReady = false;
static sqlite3 *trophyDb = nullptr;
// Открывает копию базы трофеев, чтобы не держать системную базу открытой.
static sqlite3 *openTrophyDb(const char *copyPath) {
    if (trophyDb)
        return trophyDb;
    if (!trophySqlReady) {
        if (sceSysmoduleLoadModule(SCE_SYSMODULE_SQLITE) < 0)
            return nullptr;
        SceSqliteMallocMethods mm = {trophySqlMalloc, trophySqlRealloc, trophySqlFree};
        if (sceSqliteConfigMallocMethods(&mm) < 0)
            return nullptr;
        trophySqlReady = true;
    }
    SceUID in = sceIoOpen("ur0:user/00/trophy/db/trophy_local.db", SCE_O_RDONLY, 0);
    if (in < 0)
        return nullptr;
    SceUID out = sceIoOpen(copyPath, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    if (out < 0) {
        sceIoClose(in);
        return nullptr;
    }
    std::vector<uint8_t> buf(32768);
    int n = 0;
    bool ok = true;
    while ((n = sceIoRead(in, buf.data(), buf.size())) > 0)
        if (sceIoWrite(out, buf.data(), n) != n) {
            ok = false;
            break;
        }
    sceIoClose(in);
    sceIoClose(out);
    if (!ok || n < 0)
        return nullptr;
    if (sqlite3_open_v2(copyPath, &trophyDb, 1, nullptr) != 0) {
        if (trophyDb)
            sqlite3_close(trophyDb);
        trophyDb = nullptr;
    }
    return trophyDb;
}
// Находит идентификатор набора трофеев для указанного Title ID.
static bool trophyCommId(const std::string &titleId, std::string &out) {
    std::string path = "ux0:app/" + titleId + "/sce_sys/trophy";
    SceUID d = sceIoDopen(path.c_str());
    if (d < 0)
        return false;
    SceIoDirent e{};
    bool found = false;
    while (sceIoDread(d, &e) > 0) {
        if (!std::strncmp(e.d_name, "NPWR", 4) && SCE_S_ISDIR(e.d_stat.st_mode)) {
            out = e.d_name;
            found = true;
            break;
        }
        std::memset(&e, 0, sizeof(e));
    }
    sceIoDclose(d);
    return found;
}
// Получает число открытых трофеев и сведения о последнем трофее.
static TrophyInfo readTrophyInfo(const std::string &titleId) {
    TrophyInfo none;
    std::string commid;
    if (!trophyCommId(titleId, commid))
        return none;
    sqlite3 *db = openTrophyDb(HORIZON_DATA_DIR "/trophy.db.copy");
    if (!db)
        return none;
    sqlite3_stmt *st = nullptr;
    TrophyInfo info;
    bool found = false;
    if (sqlite3_prepare_v2(
            db,
            "SELECT unlocked_trophy_num,trophy_num FROM tbl_trophy_title WHERE npcommid=?1 AND trophy_num>0 LIMIT 1",
            -1, &st, nullptr) == 0 &&
        st) {
        sqlite3_bind_text(st, 1, commid.c_str(), -1, (void (*)(void *))-1);
        if (sqlite3_step(st) == 100) {
            info.unlocked = sqlite3_column_int(st, 0);
            info.total = sqlite3_column_int(st, 1);
            found = info.total > 0;
        }
        sqlite3_finalize(st);
    }
    if (found && info.unlocked > 0 &&
        sqlite3_prepare_v2(
            db,
            "SELECT title FROM tbl_trophy_flag WHERE npcommid=?1 AND unlocked!=0 AND time_unlocked IS NOT NULL AND time_unlocked!='' ORDER BY time_unlocked DESC LIMIT 1",
            -1, &st, nullptr) == 0 &&
        st) {
        sqlite3_bind_text(st, 1, commid.c_str(), -1, (void (*)(void *))-1);
        if (sqlite3_step(st) == 100) {
            const unsigned char *name = sqlite3_column_text(st, 0);
            if (name)
                info.lastName = (const char *)name;
        }
        sqlite3_finalize(st);
    }
    return found ? info : none;
}
#else
static TrophyInfo (*testTrophies)(const std::string &) = nullptr;
static TrophyInfo readTrophyInfo(const std::string &titleId) {
    return testTrophies ? testTrophies(titleId) : TrophyInfo{};
}
#endif
// Читает трофеи в фоне: первое обращение копирует базу, а это заметно на карте памяти.
// Пока сведений нет, get возвращает пустой результат.
struct TrophyLoader {
    SDL_mutex *mutex = nullptr;
    SDL_cond *cond = nullptr;
    SDL_Thread *thread = nullptr;
    bool stop = false;
    std::vector<std::string> jobs;
    std::set<std::string> requested;
    std::map<std::string, TrophyInfo> results;
    static int run(void *data) {
        auto *self = (TrophyLoader *)data;
        SDL_LockMutex(self->mutex);
        for (;;) {
            while (!self->stop && self->jobs.empty())
                SDL_CondWait(self->cond, self->mutex);
            if (self->stop)
                break;
            // Последний запрос относится к игре, которая выбрана сейчас.
            std::string id = std::move(self->jobs.back());
            self->jobs.pop_back();
            SDL_UnlockMutex(self->mutex);
            TrophyInfo info = readTrophyInfo(id);
            SDL_LockMutex(self->mutex);
            if (info.total > 0) {
                self->results[id] = std::move(info);
                SDL_Event event{};
                event.type = SDL_USEREVENT;
                SDL_PushEvent(&event);
            }
        }
        SDL_UnlockMutex(self->mutex);
        return 0;
    }
    bool start() {
        mutex = SDL_CreateMutex();
        cond = SDL_CreateCond();
        // SQLite не хватает стандартных 64 КБ стека потока Vita.
        if (mutex && cond)
            thread = SDL_CreateThreadWithStackSize(run, "trophies", 256 * 1024, this);
        return thread != nullptr;
    }
    TrophyInfo get(const App &app) {
        if (!thread || app.isVpk || appCategory(app) == 5)
            return {};
        SDL_LockMutex(mutex);
        if (requested.insert(app.id).second) {
            jobs.push_back(app.id);
            SDL_CondSignal(cond);
        }
        auto it = results.find(app.id);
        TrophyInfo info = it == results.end() ? TrophyInfo{} : it->second;
        SDL_UnlockMutex(mutex);
        return info;
    }
    void close() {
        if (thread) {
            SDL_LockMutex(mutex);
            stop = true;
            SDL_CondSignal(cond);
            SDL_UnlockMutex(mutex);
            SDL_WaitThread(thread, nullptr);
            thread = nullptr;
        }
        if (cond)
            SDL_DestroyCond(cond);
        if (mutex)
            SDL_DestroyMutex(mutex);
        cond = nullptr;
        mutex = nullptr;
    }
};
// Выбирает идентификатор, по которому следует искать метаданные приложения.
static const std::string &metadataId(const App &app) {
    return app.isVpk && !app.packageTitleId.empty() ? app.packageTitleId : app.id;
}
static void setVpkFallbackDescription(App &app) {
    if (!app.isVpk || app.localDescription)
        return;
    app.description = russianUi ? "Пакет VPK для установки" : "VPK installation package";
    app.wrappedDescReady = false;
}

// Определяет исходную категорию по метаданным приложения.
static int appCategory(const App &app) {
    const std::string &id = app.isVpk && !app.packageTitleId.empty() ? app.packageTitleId : app.id;
    std::string cat = app.category;
    for (char &c : cat)
        if (c >= 'a' && c <= 'z')
            c -= 32;
    if (id == pkgjId)
        return 5;
    const char *tools[] = {"VITASHELL", "AUTOPLUG0", "AUTOPLUG2", "CTMANAGER",
                           "PSPEMUCFW", "MLCL00003", "SHELLBAT0"};
    for (const char *tool : tools)
        if (id == tool)
            return 5;
    if (id.rfind("NPXS", 0) == 0 || id.rfind("NPXM", 0) == 0)
        return 5;
    if (cat == "HB" || cat == "HOMEBREW")
        return 1;
    if (cat == "GDA" || cat == "APP")
        return 5;
    if (cat == "ME" || id.rfind("PSOEMU", 0) == 0)
        return 4;
    const char *ps1Prefixes[] = {"SCUS", "SCES", "SLUS", "SLES", "SLPS",
                                 "SLPM", "SCPS", "SIPS", "PAPX", "PCPX"};
    for (const char *prefix : ps1Prefixes)
        if (id.rfind(prefix, 0) == 0)
            return 4;
    if (cat == "UG" || cat == "EG" || cat == "PG" || id.rfind("PSPEMU", 0) == 0 ||
        id.rfind("PSMEMU", 0) == 0)
        return 3;
    const char *pspPrefixes[] = {"ULUS", "ULES", "UCUS", "UCES", "UCAS",
                                 "NPJH", "NPUH", "NPEH", "NPHH"};
    for (const char *prefix : pspPrefixes)
        if (id.rfind(prefix, 0) == 0)
            return 3;
    if (cat == "MG")
        return 1;
    if (id.size() == 9 && id[0] == 'P' && id[1] == 'C' && (id[2] == 'S' || id[2] == 'A') &&
        id[3] >= 'A' && id[3] <= 'Z' && id.find_first_not_of("0123456789", 4) == std::string::npos)
        return 2;
    return 1;
}
