#pragma once

#ifdef __vita__
// Callback только передает флаги главному потоку. SDL и сетевые ресурсы
// нельзя изменять непосредственно из контекста системного уведомления.
struct PowerLifecycle {
    std::atomic<unsigned> events{0};
    std::atomic<bool> stopping{false};
    SDL_Thread *thread = nullptr;

    static int callback(int, int, int info, void *raw) {
        auto *self = static_cast<PowerLifecycle *>(raw);
        constexpr unsigned mask = SCE_POWER_CB_SYSTEM_SUSPEND | SCE_POWER_CB_SYSTEM_RESUMING |
                                  SCE_POWER_CB_SYSTEM_RESUME | SCE_POWER_CB_APP_SUSPEND |
                                  SCE_POWER_CB_APP_RESUMING | SCE_POWER_CB_APP_RESUME;
        self->events.fetch_or((unsigned)info & mask, std::memory_order_relaxed);
        return 0;
    }
    static int run(void *raw) {
        auto *self = static_cast<PowerLifecycle *>(raw);
        SceUID cb = sceKernelCreateCallback("HorizonPower", 0, callback, self);
        if (cb < 0)
            return -1;
        int result = scePowerRegisterCallback(cb);
        if (result >= 0) {
            while (!self->stopping.load())
                sceKernelDelayThreadCB(100000);
            scePowerUnregisterCallback(cb);
        }
        sceKernelDeleteCallback(cb);
        return result;
    }
    void start() { thread = SDL_CreateThread(run, "power-events", this); }
    void stop() {
        stopping.store(true);
        if (thread) {
            SDL_WaitThread(thread, nullptr);
            thread = nullptr;
        }
    }
    ~PowerLifecycle() { stop(); }
};
#endif

// Системные таймеры Vita в секундах, 0 - никогда.
// Приглушением в Horizon управляем сами, поэтому системное отключаем,
// а при запуске игры и выходе возвращаем прежнее значение.
struct SystemPowerTimers {
    Uint32 sleepMs = 0;
#ifdef __vita__
    static constexpr const char *dimCategory = "/CONFIG/DISPLAY", *dimKey = "dimming_interval";
    static constexpr const char *savedPath = HORIZON_DATA_DIR "/system_dim.txt";
    int savedDim = 0;
    bool dimOff = false;

    static bool read(const char *category, const char *name, int &seconds) {
        const int result = sceRegMgrGetKeyInt(category, name, &seconds);
        char detail[64];
        std::snprintf(detail, sizeof detail, "%s=%d rc=%08X", name, seconds, (unsigned)result);
        startupMark("power.system_timer", detail);
        return result >= 0 && seconds >= 0 && seconds <= 86400;
    }
    static bool writeDim(int seconds) {
        const int result = sceRegMgrSetKeyInt(dimCategory, dimKey, seconds);
        char detail[48];
        std::snprintf(detail, sizeof detail, "%d rc=%08X", seconds, (unsigned)result);
        startupMark("power.system_dim.set", detail);
        return result >= 0;
    }
    void readSleep() {
        int seconds = 0;
        sleepMs = read("/CONFIG/POWER_SAVING", "suspend_interval", seconds) ? (Uint32)seconds * 1000u : 0u;
    }
    // Прежнее значение лежит в файле: если Horizon закрыли принудительно, его вернет следующий выход.
    void takeDim() {
        int current = 0;
        if (!read(dimCategory, dimKey, current))
            return;
        if (current > 0) {
            savedDim = current;
            FILE *f = std::fopen(savedPath, "w");
            if (!f)
                return;
            const bool written = std::fprintf(f, "%d\n", current) > 0;
            if (std::fclose(f) != 0 || !written)
                return;
            dimOff = writeDim(0);
        } else if (FILE *f = std::fopen(savedPath, "r")) {
            int saved = 0;
            if (std::fscanf(f, "%d", &saved) == 1 && saved > 0 && saved <= 86400) {
                savedDim = saved;
                dimOff = true;
            }
            std::fclose(f);
        }
    }
    void returnDim() {
        if (dimOff && writeDim(savedDim)) {
            dimOff = false;
            std::remove(savedPath);
        }
    }
#else
    void readSleep() {}
    void takeDim() {}
    void returnDim() {}
#endif
};

// Управление питанием и частотой обработки событий.

static constexpr Uint32 frameMinMs = 33, pollMs = 33, pollIdleMs = 100, pollDimmedMs = 33,
                        clockIdleMs = 3000, ftpIdleMs = 15000, prewarmIdleMs = 2500, sleepPrepareMs = 3000;
// Ожидает события небольшими интервалами, чтобы реагировать на ввод без постоянной отрисовки.
static void sleepUntilEvent(int waitMs, bool idle = false, bool dimmed = false) {
    Uint32 step = dimmed ? pollDimmedMs : (idle ? pollIdleMs : pollMs);
    Uint32 end = SDL_GetTicks() + (Uint32)waitMs;
    for (;;) {
        int left = (int)(end - SDL_GetTicks());
        if (left <= 0)
            return;
        SDL_Delay(std::min<Uint32>(step, (Uint32)left));
        SDL_PumpEvents();
        if (SDL_HasEvents(SDL_FIRSTEVENT, SDL_LASTEVENT))
            return;
    }
}

static constexpr bool showStats = false;
// Управляет частотами Vita в активном режиме, при простое и повышенной нагрузке.
struct PowerClocks {
    enum Mode { modeUnknown = -1, modeIdle = 0, modeActive = 1, modeBoost = 2, modeInstall = 3, modeDimmed = 4 };
    Mode mode = modeUnknown;
    bool low = false;
    int armNow = 0, busNow = 0, gpuNow = 0, xbarNow = 0;
#ifdef __vita__
    int arm = scePowerGetArmClockFrequency();
    int bus = scePowerGetBusClockFrequency();
    int gpu = scePowerGetGpuClockFrequency();
    int xbar = scePowerGetGpuXbarClockFrequency();
#endif

    void apply(int armMhz, int busMhz, int gpuMhz, int xbarMhz) {
#ifdef __vita__
        if (scePowerGetArmClockFrequency() != armMhz)
            scePowerSetArmClockFrequency(armMhz);
        if (scePowerGetBusClockFrequency() != busMhz)
            scePowerSetBusClockFrequency(busMhz);
        if (scePowerGetGpuClockFrequency() != gpuMhz)
            scePowerSetGpuClockFrequency(gpuMhz);
        if (scePowerGetGpuXbarClockFrequency() != xbarMhz)
            scePowerSetGpuXbarClockFrequency(xbarMhz);

        armNow = scePowerGetArmClockFrequency();
        busNow = scePowerGetBusClockFrequency();
        gpuNow = scePowerGetGpuClockFrequency();
        xbarNow = scePowerGetGpuXbarClockFrequency();
#else
        armNow = armMhz;
        busNow = busMhz;
        gpuNow = gpuMhz;
        xbarNow = xbarMhz;
#endif
    }

    // Установка идет на максимальных частотах даже с погашенным экраном. Загрузка их не повышает,
    // а с погашенным экраном работает на минимальных.
    void update(bool idle, bool boost, bool installing, bool dimmed) {
        Mode target = installing ? modeInstall
                      : boost    ? modeBoost
                      : dimmed   ? modeDimmed
                      : idle     ? modeIdle
                                 : modeActive;
        // Сохраняем аналоговый опрос кнопок при затемнении и частоты,
        // выбранные системой при запуске Horizon. Частоты простоя включаем
        // после первого перехода в простой.
        bool targetLow = false;
        if (low != targetLow) {
#ifdef __vita__
            sceCtrlSetSamplingMode(targetLow ? SCE_CTRL_MODE_DIGITAL : SCE_CTRL_MODE_ANALOG);
#endif
            low = targetLow;
        }
        Mode previousMode = mode;
        if (target == modeInstall) {
            if (previousMode != modeInstall)
                apply(444, 222, 222, 166);
        } else if (target == modeDimmed) {
            if (previousMode != modeDimmed)
                apply(41, 55, 41, 83);
        } else if (target == modeBoost) {
            if (previousMode != modeBoost)
                apply(333, 222, 166, 166);
        } else {
            // Возвращаем исходные системные частоты после нагрузки.
            if (previousMode != modeUnknown && previousMode != modeActive) {
#ifdef __vita__
                apply(arm, bus, gpu, xbar);
#endif
            }
#ifdef __vita__
            else {
                armNow = scePowerGetArmClockFrequency();
                busNow = scePowerGetBusClockFrequency();
                gpuNow = scePowerGetGpuClockFrequency();
                xbarNow = scePowerGetGpuXbarClockFrequency();
            }
#endif
        }
        mode = target;
    }

    void restore() {
        mode = modeUnknown;
        low = false;
#ifdef __vita__
        apply(arm, bus, gpu, xbar);
        sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
#endif
    }
};

// Формирует повтор навигации при удержании направления.
struct DirectionRepeat {
    int direction = 0;
    Uint32 next = 0;
    void press(int dir, Uint32 now) {
        direction = dir;
        next = now + 350;
    }
    void release(int dir) {
        if (direction == dir)
            direction = 0;
    }
    int poll(Uint32 now) {
        if (direction && SDL_TICKS_PASSED(now, next)) {
            next = now + 120;
            return direction;
        }
        return 0;
    }
};
