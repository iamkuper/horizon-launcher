#pragma once

// Удаление установленных приложений через системный установщик Vita.

// Удаляем только приложения с карты памяти. Системные, картриджи, магазин и сам Horizon не трогаем.
static bool canUninstall(const App &app) {
    if (app.demo || app.isVpk || !validId(app.id) || app.id == storeId || app.id == selfTitleId || app.id == updaterTitleId ||
        app.id.rfind("NPXS", 0) == 0 || app.id.rfind("NPXM", 0) == 0)
        return false;
#ifdef __vita__
    return app.imageRoot == "ux0:app/" + app.id + "/sce_sys/";
#else
    return !app.imageRoot.empty();
#endif
}

struct Uninstaller {
    SDL_Thread *thread = nullptr;
    std::atomic<bool> done{false};
    std::string id;
    bool ok = false;
    static int run(void *raw) {
        auto &self = *static_cast<Uninstaller *>(raw);
#ifdef __vita__
        bool powerLocked = sceKernelPowerLock(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND) >= 0;
        self.ok = UpdateService::runPromoter(
            [&] { return scePromoterUtilityDeletePkg(self.id.c_str()); });
        if (powerLocked)
            sceKernelPowerUnlock(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
#endif
        startupMark(self.ok ? "uninstall.done" : "uninstall.failed", self.id.c_str());
        self.done.store(true);
        SDL_Event event{};
        event.type = SDL_USEREVENT;
        SDL_PushEvent(&event);
        return 0;
    }
    bool start(const App &app) {
        if (thread || !canUninstall(app))
            return false;
        id = app.id;
        ok = false;
        done.store(false);
        thread = SDL_CreateThread(run, "uninstall", this);
        return thread != nullptr;
    }
    bool running() const {
        return thread != nullptr;
    }
    bool take(std::string &removedId, bool &success) {
        if (!thread || !done.load())
            return false;
        finish();
        removedId = id;
        success = ok;
        return true;
    }
    void finish() {
        if (thread)
            SDL_WaitThread(thread, nullptr);
        thread = nullptr;
    }
    ~Uninstaller() { finish(); }
};
