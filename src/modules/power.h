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
// Приглушением в Horizon управляем сами, поэтому системное отключаем. Свое время автосна ставим
// в системный таймер: усыпляет приставку всегда система. В играх оно тоже действует. При выходе из
// Horizon возвращаем прежнее, а затемнение - и при запуске игры.
struct SystemPowerTimers {
    Uint32 sleepMs = 0;
#ifdef __vita__
    static constexpr const char *dimCategory = "/CONFIG/DISPLAY", *dimKey = "dimming_interval";
    static constexpr const char *savedPath = HORIZON_DATA_DIR "/system_dim.txt";
    int savedDim = 0;
    bool dimOff = false;
    static constexpr const char *sleepCategory = "/CONFIG/POWER_SAVING", *sleepKey = "suspend_interval";
    static constexpr const char *savedSleepPath = HORIZON_DATA_DIR "/system_sleep.txt";
    int savedSleep = -1; // Системное значение, пока вместо него стоит наше, -1: стоит системное.
    int sleepChosen = 0;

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
        sleepMs = read(sleepCategory, sleepKey, seconds) ? (Uint32)seconds * 1000u : 0u;
    }
    static bool writeSleep(int seconds) {
        const int result = sceRegMgrSetKeyInt(sleepCategory, sleepKey, seconds);
        char detail[48];
        std::snprintf(detail, sizeof detail, "%d rc=%08X", seconds, (unsigned)result);
        startupMark("power.system_sleep.set", detail);
        return result >= 0;
    }
    // Запустили игру или Horizon закрыли принудительно: в системе осталось наше время, прежнее в файле.
    void recoverSleep() {
        FILE *f = std::fopen(savedSleepPath, "r");
        if (!f)
            return;
        int saved = -1, chosen = -1, current = -1;
        const int count = std::fscanf(f, "%d %d", &saved, &chosen);
        std::fclose(f);
        // Время успели поменять в настройках приставки: оно важнее сохраненного.
        if (count == 2 && read(sleepCategory, sleepKey, current) && current != chosen) {
            std::remove(savedSleepPath);
            return;
        }
        if (count >= 1 && saved >= 0 && saved <= 86400)
            savedSleep = saved;
        returnSleep();
    }
    // seconds 0: системное время без изменений. Повторные вызовы ничего не стоят.
    void chooseSleep(int seconds) {
        if (seconds == sleepChosen)
            return;
        sleepChosen = seconds;
        if (!seconds) {
            returnSleep();
            return;
        }
        int current = savedSleep;
        if (current < 0 && !read(sleepCategory, sleepKey, current))
            return;
        FILE *f = std::fopen(savedSleepPath, "w");
        if (!f)
            return;
        const bool written = std::fprintf(f, "%d %d\n", current, seconds) > 0;
        if (std::fclose(f) != 0 || !written)
            return;
        savedSleep = current;
        writeSleep(seconds);
        readSleep();
    }
    void returnSleep() {
        if (savedSleep >= 0 && writeSleep(savedSleep)) {
            savedSleep = -1;
            std::remove(savedSleepPath);
        }
        sleepChosen = 0;
        readSleep();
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
    void recoverSleep() {}
    void chooseSleep(int) {}
    void returnSleep() {}
    void takeDim() {}
    void returnDim() {}
#endif
};

// Управление питанием и частотой обработки событий.

static constexpr Uint32 frameMinMs = 33, pollMs = 33, pollIdleMs = 100, pollDimmedMs = 50,
                        ftpIdleMs = 15000, prewarmIdleMs = 2500, sleepPrepareMs = 15000;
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

// Управляет частотами Vita в активном режиме, при простое и повышенной нагрузке.
struct PowerClocks {
    enum Mode { modeUnknown, modeActive, modeBoost, modeInstall, modeDimmed };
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

    // Для отладочной строки: частоты могла изменить система или другой плагин.
    void refresh() {
#ifdef __vita__
        armNow = scePowerGetArmClockFrequency();
        busNow = scePowerGetBusClockFrequency();
        gpuNow = scePowerGetGpuClockFrequency();
        xbarNow = scePowerGetGpuXbarClockFrequency();
#endif
    }

    // Интерфейсу хватает 83 МГц. Выше поднимаемся только под нагрузкой: подготовка видимых обложек,
    // чтение библиотеки, обновление каталога и установка, она идет на максимуме даже с погашенным
    // экраном. С погашенным экраном без нагрузки минимальные частоты приставки.
    void update(bool boost, bool installing, bool dimmed) {
        const Mode target = installing ? modeInstall : boost ? modeBoost : dimmed ? modeDimmed : modeActive;
        if (target == mode)
            return;
        if (target == modeInstall)
            apply(444, 222, 222, 166);
        else if (target == modeBoost)
            apply(333, 222, 166, 166);
        else if (target == modeActive)
            apply(83, 55, 55, 83);
        else
            apply(41, 55, 41, 83);
        mode = target;
    }

    // Перед закрытием: частоты не ниже обычных, чтобы процесс завершился быстро.
    void hurry() {
#ifdef __vita__
        apply(std::max(arm, 333), std::max(bus, 222), gpu, xbar);
#endif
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
