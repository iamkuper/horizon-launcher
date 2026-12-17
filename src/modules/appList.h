#pragma once

// Список всех установленных приложений: полный размер и дата установки.

// Дата установки в виде ГГГГ-ММ-ДД или пустая строка.
// Обновление меняет дату изменения папки, а перенос карты - дату создания, поэтому берем раннюю.
static std::string appInstallDate(const App &app) {
    const std::string path = appRootPath(app);
    if (path.empty())
        return "";
    char value[32];
#ifdef __vita__
    SceIoStat st{};
    if (sceIoGetstat(path.c_str(), &st) < 0)
        return "";
    std::string result;
    for (const SceDateTime &t : {st.st_ctime, st.st_mtime}) {
        if (t.year < 2011 || t.year > 2099)
            continue;
        std::snprintf(value, sizeof value, "%04d-%02d-%02d", (int)t.year, (int)t.month, (int)t.day);
        if (result.empty() || result > value)
            result = value;
    }
    return result;
#else
    struct stat st{};
    if (stat(path.c_str(), &st) != 0)
        return "";
    const time_t stamp = std::min(st.st_birthtime, st.st_mtime);
    const tm *date = std::localtime(&stamp);
    if (!date)
        return "";
    std::strftime(value, sizeof value, "%Y-%m-%d", date);
    return value;
#endif
}

struct AppListRow {
    std::string id, title, date;
    uint64_t bytes = 0;
    bool measured = false;
};

// Считает размеры приложений по очереди в одном фоновом потоке.
struct AppSizeLoader {
    struct Job {
        std::string id;
        std::vector<std::string> paths;
    };
    SDL_mutex *mutex = nullptr;
    SDL_cond *cond = nullptr;
    SDL_Thread *thread = nullptr;
    bool stop = false;
    std::atomic<bool> abort{false};
    std::string current;
    std::deque<Job> jobs;
    std::map<std::string, uint64_t> results;

    static int run(void *data) {
        auto *self = (AppSizeLoader *)data;
        SDL_LockMutex(self->mutex);
        for (;;) {
            while (!self->stop && self->jobs.empty())
                SDL_CondWait(self->cond, self->mutex);
            if (self->stop)
                break;
            const Job job = std::move(self->jobs.front());
            self->jobs.pop_front();
            self->current = job.id;
            self->abort.store(false);
            SDL_UnlockMutex(self->mutex);
            uint64_t bytes = 0;
            for (const std::string &path : job.paths)
                bytes += measureAppPath(path, 0, &self->abort);
            SDL_LockMutex(self->mutex);
            self->current.clear();
            if (!self->abort.load())
                self->results[job.id] = bytes;
            SDL_CondBroadcast(self->cond);
            SDL_Event event{};
            event.type = SDL_USEREVENT;
            SDL_PushEvent(&event);
        }
        SDL_UnlockMutex(self->mutex);
        return 0;
    }
    // Заменяет очередь. Прежние размеры остаются, пока не посчитаны новые.
    void request(std::deque<Job> wanted) {
        if (!mutex)
            mutex = SDL_CreateMutex();
        if (!cond)
            cond = SDL_CreateCond();
        if (!mutex || !cond)
            return;
        SDL_LockMutex(mutex);
        jobs = std::move(wanted);
        SDL_CondBroadcast(cond);
        SDL_UnlockMutex(mutex);
        // Обход вложенных папок требует больше стандартных 64 КБ стека.
        if (!thread)
            thread = SDL_CreateThreadWithStackSize(run, "app-sizes", 256 * 1024, this);
    }
    // Прекращает подсчет, когда экран закрыт.
    void cancel() {
        if (!mutex)
            return;
        SDL_LockMutex(mutex);
        jobs.clear();
        abort.store(true);
        SDL_UnlockMutex(mutex);
    }
    // Закрывает папки приложения перед удалением.
    void forget(const std::string &id) {
        if (!mutex)
            return;
        SDL_LockMutex(mutex);
        jobs.erase(std::remove_if(jobs.begin(), jobs.end(), [&](const Job &j) { return j.id == id; }),
                   jobs.end());
        while (thread && current == id) {
            abort.store(true);
            SDL_CondWait(cond, mutex);
        }
        SDL_UnlockMutex(mutex);
    }
    bool get(const std::string &id, uint64_t &bytes) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        auto it = results.find(id);
        const bool found = it != results.end();
        if (found)
            bytes = it->second;
        SDL_UnlockMutex(mutex);
        return found;
    }
    void close() {
        if (thread) {
            SDL_LockMutex(mutex);
            stop = true;
            abort.store(true);
            SDL_CondBroadcast(cond);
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
