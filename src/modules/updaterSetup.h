#pragma once

// Horizon Updater: маленькое приложение, которое обновляет сам Horizon.
// Horizon заранее ставит его в фоне и передает ему управление по кнопке «Установить».

static std::string installedAppVer(const std::string &titleId) {
#ifdef __vita__
    return sfo("ux0:app/" + titleId + "/sce_sys/param.sfo")["APP_VER"];
#else
    return sfo("build/app/" + titleId + "/sce_sys/param.sfo")["APP_VER"];
#endif
}
// Распаковывает проверенный VPK и передает его системному установщику.
static bool installVerifiedPackage(const std::string &vpk, const std::string &folder,
                                   const std::string &titleId) {
    removeTree(folder);
    bool ok = packageHasTitle(vpk, titleId) && zipExtractAll(vpk, folder) &&
              UpdateService::fileSize(folder + "/eboot.bin") > 0 &&
              UpdateService::promoteFolder(folder, titleId);
    removeTree(folder);
    return ok;
}

struct UpdaterSetup {
    SDL_Thread *thread = nullptr;
    std::atomic<bool> done{false}, installing{false};
    std::string url;
    bool ok = false;
    static bool installed() { return !installedAppVer(updaterTitleId).empty(); }
    // Подходит Updater из того же релиза или новее.
    static bool current(const SelfRelease &release) {
        const std::string version = installedAppVer(updaterTitleId);
        return !version.empty() && version >= releaseAppVer(release.version);
    }
    static int run(void *raw) {
        auto &self = *static_cast<UpdaterSetup *>(raw);
        const std::string base = UpdateService::root() + "/horizon-updater";
        const std::string vpk = base + ".vpk";
        startupMark("updater.setup.begin");
        std::string body;
        long code = 0;
        bool ready = httpGetJson(self.url, body, code, 180) && !appClosing.load();
        if (ready) {
            makeDirectories(UpdateService::root());
            std::ofstream f(vpk, std::ios::binary | std::ios::trunc);
            f.write(body.data(), (std::streamsize)body.size());
            f.close();
            ready = (bool)f;
        }
        std::string().swap(body);
        if (ready) {
            self.installing.store(true);
#ifdef __vita__
            bool locked = sceKernelPowerLock(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND) >= 0;
#endif
            ready = installVerifiedPackage(vpk, base + ".extract", updaterTitleId);
#ifdef __vita__
            if (locked)
                sceKernelPowerUnlock(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
#endif
            self.installing.store(false);
        }
        std::remove(vpk.c_str());
        self.ok = ready;
        startupMark(ready ? "updater.setup.done" : "updater.setup.failed");
        self.done.store(true);
        SDL_Event event{};
        event.type = SDL_USEREVENT;
        SDL_PushEvent(&event);
        return 0;
    }
    bool start(const SelfRelease &release) {
        if (thread || release.updaterUrl.empty())
            return false;
        url = release.updaterUrl;
        ok = false;
        done.store(false);
        thread = SDL_CreateThread(run, "updater-setup", this);
        return thread != nullptr;
    }
    bool running() const { return thread != nullptr; }
    bool take(bool &success) {
        if (!thread || !done.load())
            return false;
        close();
        success = ok;
        return true;
    }
    void close() {
        if (thread)
            SDL_WaitThread(thread, nullptr);
        thread = nullptr;
    }
    ~UpdaterSetup() { close(); }
};
