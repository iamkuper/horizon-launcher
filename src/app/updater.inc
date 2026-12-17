// Horizon Updater: скачивает новую версию Horizon, ставит ее и возвращает в лаунчер.
// Собирается из тех же модулей с флагом HORIZON_UPDATER.

enum class UpdateStage { checking, downloading, verifying, installing, asking, plugins, restarting, finished, latest, skipped, failed };

// Возвращает в Horizon. Вызываем при любом исходе, даже если сам Updater не смог открыться.
static int returnToHorizon() {
#ifdef __vita__
    const std::string uri = std::string("psgm:play?titleid=") + selfTitleId;
    sceAppMgrLaunchAppByUri(0x20000, uri.c_str());
    sceKernelExitProcess(0);
#endif
    return 0;
}

struct UpdaterWork {
    SDL_Thread *thread = nullptr;
    std::mutex mutex;
    std::atomic<bool> done{false};
    UpdateStage stage = UpdateStage::checking;
    std::string version, error;
    uint64_t received = 0, total = 0;
    std::atomic<int> answer{0}; // Ответ на вопрос о плагинах: 1 установить, -1 не сейчас.
    std::atomic<bool> restart{false}, rival{false};

    void show(UpdateStage next, const char *reason = "") {
        std::lock_guard<std::mutex> lock(mutex);
        stage = next;
        error = reason;
#ifdef __vita__
        static const char *names[] = {"checking", "downloading", "verifying", "installing",
                                      "asking", "plugins", "restarting", "finished", "latest", "skipped", "failed"};
        if (FILE *f = std::fopen("ux0:data/Horizon/updater.log", "a")) {
            std::fprintf(f, "%lld %s %s %s\n", (long long)time(nullptr), names[(int)next],
                         version.c_str(), reason);
            std::fclose(f);
        }
#endif
    }
    // Ждет ответа минуту. Без ответа возвращаемся, и вопрос задаст сам Horizon.
    int ask(bool hasRival) {
        rival.store(hasRival);
        answer.store(0);
        show(UpdateStage::asking);
        for (int i = 0; i < 600 && !answer.load() && !appClosing.load(); ++i)
            SDL_Delay(100);
        return answer.load();
    }
    // Плагины лежат внутри Updater и относятся к той же версии, что и Horizon.
    void finish(UpdateStage end) {
#ifdef __vita__
        const PluginSetup setup;
        const PluginSetup::State state = setup.state();
        if (setup.available() && state != PluginSetup::current &&
            (state == PluginSetup::outdated || !pluginsDeclined())) {
            const int wanted = state == PluginSetup::outdated ? 1 : ask(setup.rivalActive());
            if (wanted < 0)
                setPluginsDeclined(true);
            if (wanted > 0 && !appClosing.load()) {
                show(UpdateStage::plugins);
                const PluginSetup::Result result = setup.install();
                if (result == PluginSetup::done) {
                    setPluginsDeclined(false);
                    restart.store(true);
                    return show(UpdateStage::restarting);
                }
                // Horizon уже обновлен. Он повторит установку плагинов и сообщит об ошибке.
                show(UpdateStage::plugins, pluginErrorText(result));
            }
        }
#else
        if (std::getenv("HORIZON_UPDATER_PLUGINS") && ask(true) > 0) {
            show(UpdateStage::plugins);
            SDL_Delay(800);
            restart.store(true);
            return show(UpdateStage::restarting);
        }
#endif
        show(end);
    }
#ifdef __vita__
    // 1: файл готов, 0: ошибка сети или отмена, -1: карта памяти не приняла данные.
    int download(const std::string &url, const std::string &path) {
        struct Context {
            UpdaterWork *work;
            FILE *out;
            uint64_t offset;
            bool writeFailed;
        };
        auto write = [](char *data, size_t size, size_t count, void *raw) -> size_t {
            auto &c = *(Context *)raw;
            size_t written = std::fwrite(data, 1, size * count, c.out);
            c.writeFailed = written != size * count;
            return written;
        };
        auto progress = [](void *raw, curl_off_t total, curl_off_t now, curl_off_t,
                           curl_off_t) -> int {
            auto &c = *(Context *)raw;
            std::lock_guard<std::mutex> lock(c.work->mutex);
            c.work->received = c.offset + (uint64_t)now;
            c.work->total = total > 0 ? c.offset + (uint64_t)total : 0;
            return appClosing.load() ? 1 : 0;
        };
        // После обрыва продолжаем с того же места.
        for (int attempt = 0; attempt < 5 && !appClosing.load(); ++attempt) {
            if (attempt)
                SDL_Delay(2000);
            const uint64_t offset = UpdateService::fileSize(path);
            FILE *out = std::fopen(path.c_str(), offset ? "ab" : "wb");
            if (!out)
                return -1;
            CURL *curl = curl_easy_init();
            std::vector<char> bundle;
            if (!curl || !setCurlCaBundle(curl, bundle)) {
                if (curl)
                    curl_easy_cleanup(curl);
                std::fclose(out);
                return 0;
            }
            Context context{this, out, offset, false};
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_USERAGENT, "HorizonUpdater/" HORIZON_VERSION);
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
            // Обрываем соединение, по которому 30 секунд ничего не приходит.
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
            curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
            curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
            curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +write);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &context);
            curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
            curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, +progress);
            curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &context);
            if (offset)
                curl_easy_setopt(curl, CURLOPT_RESUME_FROM_LARGE, (curl_off_t)offset);
            const CURLcode result = curl_easy_perform(curl);
            long http = 0;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http);
            curl_easy_cleanup(curl);
            const bool closed = std::fclose(out) == 0;
            if (context.writeFailed || !closed)
                return -1;
            if (result == CURLE_OK)
                return 1;
            if (offset && (http == 416 || result == CURLE_RANGE_ERROR)) {
                // Сервер не продолжает этот файл: либо он уже полный, либо его пора скачать заново.
                if (packageHasTitle(path, selfTitleId))
                    return 1;
                std::remove(path.c_str());
            }
        }
        return 0;
    }
    void update() {
        show(UpdateStage::checking);
        // Без сети сразу возвращаемся. Ждем, только если Wi-Fi уже подключается.
        int network = 0;
        for (int i = 0; i < 100 && !appClosing.load(); ++i, SDL_Delay(100)) {
            if (sceNetCtlInetGetState(&network) < 0)
                network = 0;
            if (network == 3 || (network == 0 && i >= 10))
                break;
        }
        if (network != 3)
            return show(UpdateStage::skipped, "No internet connection");
        SelfRelease release;
        std::string body;
        long code = 0;
        if (!httpGetJson(selfReleaseApi, body, code) || !parseSelfRelease(body, release))
            // GitHub ограничивает число запросов. Тогда берем релиз, который уже нашел Horizon.
            release = readSelfRelease(HORIZON_DATA_DIR "/self_update.tsv");
        if (!validSelfRelease(release))
            return show(UpdateStage::skipped, "Could not check for updates");
        const std::string installed = installedAppVer(selfTitleId),
                          latest = releaseAppVer(release.version);
        {
            std::lock_guard<std::mutex> lock(mutex);
            version = release.version;
        }
        if (!installed.empty() && !latest.empty() && installed >= latest)
            return finish(UpdateStage::latest);

        const std::string base = UpdateService::root() + "/horizon-" + release.version,
                          vpk = base + ".self.part";
        makeDirectories(UpdateService::root());
        show(UpdateStage::downloading);
        const int result = download(release.url, vpk);
        if (result < 0)
            return show(UpdateStage::failed, "Not enough space on the memory card");
        if (!result)
            return show(UpdateStage::skipped, "Could not download the update");
        show(UpdateStage::verifying);
        const std::string folder = base + ".self.extract";
        removeTree(folder);
        bool broken = false, full = false;
        makeDirectories(folder);
        broken = !packageHasTitle(vpk, selfTitleId) || !extractArchive(vpk, folder, &full) ||
                 !UpdateService::fileSize(folder + "/eboot.bin");
        if (broken) {
            removeTree(folder);
            if (full)
                return show(UpdateStage::failed, "Not enough space on the memory card");
            std::remove(vpk.c_str());
            return show(UpdateStage::failed, "The downloaded file is damaged");
        }
        if (appClosing.load()) {
            removeTree(folder);
            return;
        }
        show(UpdateStage::installing);
        sceShellUtilLock((SceShellUtilLockType)(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN |
                                                SCE_SHELL_UTIL_LOCK_TYPE_QUICK_MENU));
        const bool ok = UpdateService::promoteFolder(folder, selfTitleId);
        sceShellUtilUnlock((SceShellUtilLockType)(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN |
                                                  SCE_SHELL_UTIL_LOCK_TYPE_QUICK_MENU));
        removeTree(folder);
        if (!ok)
            return show(UpdateStage::failed, "Could not install the update");
        std::remove(vpk.c_str());
        finish(UpdateStage::finished);
    }
#else
    // На Mac показываем ход обновления без сети и установки.
    void update() {
        show(UpdateStage::checking);
        SDL_Delay(600);
        if (std::getenv("HORIZON_UPDATER_OFFLINE"))
            return show(UpdateStage::skipped, "No internet connection");
        version = "0.8.7";
        show(UpdateStage::downloading);
        for (int i = 0; i <= 40; ++i, SDL_Delay(50)) {
            std::lock_guard<std::mutex> lock(mutex);
            total = 3949755;
            received = total * i / 40;
        }
        show(UpdateStage::verifying);
        SDL_Delay(800);
        show(UpdateStage::installing);
        SDL_Delay(1200);
        if (std::getenv("HORIZON_UPDATER_FAIL"))
            return show(UpdateStage::failed, "Could not install the update");
        finish(UpdateStage::finished);
    }
#endif
    static int run(void *raw) {
        auto &work = *static_cast<UpdaterWork *>(raw);
#ifdef __vita__
        const bool locked = sceKernelPowerLock(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND) >= 0;
#endif
        work.update();
#ifdef __vita__
        if (locked)
            sceKernelPowerUnlock(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
#endif
        work.done.store(true);
        return 0;
    }
    void start() {
        close();
        appClosing.store(false);
        done.store(false);
        received = total = 0;
        thread = SDL_CreateThread(run, "horizon-update", this);
        if (!thread) {
            show(UpdateStage::failed, "Could not start the update");
            done.store(true);
        }
    }
    void close() {
        if (thread)
            SDL_WaitThread(thread, nullptr);
        thread = nullptr;
    }
};

int main(int argc, char **argv) {
    std::string shot;
    int frames = 0;
    for (int i = 1; i + 1 < argc; ++i) {
        if (!std::strcmp(argv[i], "--shot"))
            shot = argv[i + 1];
        else if (!std::strcmp(argv[i], "--frames"))
            frames = std::atoi(argv[i + 1]);
    }
#ifdef __vita__
    const std::string fontPath = "app0:assets/font.png", iconPath = "app0:assets/icon.png";
    russianUi = readSettings(HORIZON_DATA_DIR "/settings.txt").values[11] == 1;
    sceIoMkdir("ux0:data/Horizon", 0777);
    std::remove("ux0:data/Horizon/updater.log");
    curl_global_init(CURL_GLOBAL_DEFAULT);
    sceShellUtilInitEvents(0);
#else
    const std::string fontPath = "assets/font.png", iconPath = "assets/icon0.png";
    russianUi = readSettings("settings.txt").values[11] == 1;
#endif
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    SDL_SetHint(SDL_HINT_RENDER_BATCHING, "1");
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
        return returnToHorizon();
    SDL_Window *window =
        SDL_CreateWindow("Horizon Updater", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                         screenWidth, screenHeight, SDL_WINDOW_SHOWN);
    int driver = -1;
#ifdef __vita__
    for (int i = 0; i < SDL_GetNumRenderDrivers(); ++i) {
        SDL_RendererInfo info{};
        if (SDL_GetRenderDriverInfo(i, &info) == 0 && info.name &&
            !std::strcmp(info.name, "VITA gxm"))
            driver = i;
    }
#endif
    renderer = window ? SDL_CreateRenderer(window, driver, SDL_RENDERER_ACCELERATED) : nullptr;
    if (!renderer)
        return returnToHorizon();
#ifndef __vita__
    SDL_RenderSetLogicalSize(renderer, screenWidth, screenHeight);
#endif
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    fontTex = pngTexture(fontPath);
    if (!fontTex)
        return returnToHorizon();
    SDL_SetTextureBlendMode(fontTex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(fontTex, SDL_ScaleModeLinear);
    SDL_Texture *icon = createStoreIntroLogo(iconPath, 20),
                *background = createBackgroundGlowMask();
    // Тот же фон, что в лаунчере.
    if (background)
        SDL_SetTextureColorMod(background, 40, 60, 78);
#ifdef __vita__
    VitaNetworkBootstrap network;
    if (network.start())
        while (!network.isFinished())
            SDL_Delay(10);
#endif

    UpdaterWork work;
    work.start();
    float shown = 0;
    Uint32 leaveAt = 0;
    uint32_t previousButtons = ~0u;
    for (bool quit = false; !quit;) {
        bool confirm = false, back = false;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
#ifndef __vita__
            if (event.type == SDL_QUIT)
                back = quit = true;
            if (event.type == SDL_KEYDOWN) {
                confirm = confirm || event.key.keysym.sym == SDLK_RETURN;
                back = back || event.key.keysym.sym == SDLK_ESCAPE;
            }
#endif
        }
#ifdef __vita__
        SceCtrlData pad{};
        sceCtrlPeekBufferPositive(0, &pad, 1);
        const uint32_t pressed = pad.buttons & ~previousButtons;
        previousButtons = pad.buttons;
        confirm = pressed & SCE_CTRL_CROSS;
        back = pressed & SCE_CTRL_CIRCLE;
        // Экран не должен гаснуть, пока идет обновление.
        sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
#endif
        UpdateStage stage;
        std::string version, error;
        uint64_t received, total;
        {
            std::lock_guard<std::mutex> lock(work.mutex);
            stage = work.stage;
            version = work.version;
            error = work.error;
            received = work.received;
            total = work.total;
        }
        const bool failed = stage == UpdateStage::failed,
                   skipped = stage == UpdateStage::skipped,
                   ended = stage == UpdateStage::finished || stage == UpdateStage::latest ||
                           stage == UpdateStage::restarting,
                   asking = stage == UpdateStage::asking;
        if (asking && (confirm || back))
            work.answer.store(confirm ? 1 : -1);
        if (failed && confirm && work.done.load()) {
            shown = 0;
            work.start();
            continue;
        }
        if (back && failed)
            quit = true;
        // Обновить сейчас нельзя: показываем причину и возвращаемся сами.
        if (ended || skipped) {
            if (!leaveAt)
                leaveAt = SDL_GetTicks() + (stage == UpdateStage::restarting ? 3000 : 1500);
            if (SDL_TICKS_PASSED(SDL_GetTicks(), leaveAt))
                quit = true;
        }

        // Скачивание занимает большую часть шкалы. Установщик системы своего прогресса не сообщает.
        const float loaded = total ? (float)((double)received / total) : 0.f;
        const float target = stage == UpdateStage::checking      ? 0.f
                             : stage == UpdateStage::downloading ? loaded * .8f
                             : stage == UpdateStage::verifying   ? .85f
                             : stage == UpdateStage::installing  ? .9f
                             : asking || stage == UpdateStage::plugins ? .95f
                             : ended                             ? 1.f
                                                                 : shown;
        shown += (target - shown) * .15f;
        if (ended && shown > .995f)
            shown = 1;

        std::string status;
        switch (stage) {
        case UpdateStage::checking: status = tr("Checking for updates"); break;
        case UpdateStage::downloading:
            status = total ? formatDownloadProgress(received, total, russianUi)
                           : std::string(russianUi ? "Загрузка" : "Downloading");
            break;
        case UpdateStage::verifying: status = tr("Verifying and unpacking"); break;
        case UpdateStage::installing: status = tr("Installing. Do not turn off the console"); break;
        case UpdateStage::asking: break;
        case UpdateStage::plugins: status = tr("Updating the plugins"); break;
        case UpdateStage::restarting: status = tr("Plugins are ready. Restarting the console"); break;
        case UpdateStage::finished: status = tr("Done. Returning to Horizon"); break;
        case UpdateStage::latest: status = tr("The latest version is already installed"); break;
        case UpdateStage::skipped:
            status = tr(error) + ". " + tr("Returning to Horizon");
            break;
        case UpdateStage::failed: status = tr(error); break;
        }
        const std::string title =
            (russianUi ? "Обновление Horizon" : "Horizon update") +
            (version.empty() ? std::string() : " " + version);

        SDL_SetRenderDrawColor(renderer, 8, 15, 22, 255);
        SDL_RenderClear(renderer);
        if (background)
            SDL_RenderCopy(renderer, background, nullptr, nullptr);
        if (icon) {
            SDL_Rect box{(screenWidth - 128) / 2, 92, 128, 128};
            SDL_RenderCopy(renderer, icon, nullptr, &box);
        }
        if (asking) {
            const std::string question = tr("Install the Horizon plugins?");
            text((screenWidth - textWidth(question, 24)) / 2, 278, question, 24);
            wrappedText(180, 326, pluginOfferText(work.rival.load()), 17, 600, 6, {205, 224, 240, 235});
        }
        const int barX = 160, barW = screenWidth - 2 * barX, barY = 330;
        text((screenWidth - textWidth(title, 28)) / 2, 228, title, 28);
        if (!asking) {
        text(barX, barY - 36, status, 18,
             failed ? SDL_Color{255, 170, 150, 255} : SDL_Color{205, 224, 240, 235});
        if (!failed) {
            const std::string percent = std::to_string((int)std::lround(shown * 100)) + "%";
            text(barX + barW - textWidth(percent, 18), barY - 36, percent, 18);
        }
        roundRect(barX, barY, barW, 10, 5, {255, 255, 255, 34});
        if (shown * barW >= 10)
            roundRect(barX, barY, (int)(shown * barW), 10, 5,
                      failed ? SDL_Color{190, 110, 95, 255} : SDL_Color{92, 178, 240, 255});
        }
        auto hint = [&](int id, int x, const std::string &label) {
            buttonIcon(id, x, 501, 18, 220);
            text(x + 25, 510 - (int)std::round(32.f * 15 / 58.f), label, 15, {230, 238, 244, 220});
            return x + 59 + textWidth(label, 15);
        };
        if (failed)
            hint(4, hint(0, 50, tr("Try again")), tr("Return to Horizon"));
        if (asking)
            hint(4, hint(0, 50, russianUi ? "Установить" : "Install"), tr("Not now"));
        if (frames > 0 && --frames == 0 && !shot.empty()) {
            SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, screenWidth, screenHeight, 32,
                                                                  SDL_PIXELFORMAT_ARGB8888);
            int w = 0, h = 0;
            SDL_GetRendererOutputSize(renderer, &w, &h);
            if (surface && w == screenWidth &&
                SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888, surface->pixels,
                                     surface->pitch) == 0)
                SDL_SaveBMP(surface, shot.c_str());
            SDL_FreeSurface(surface);
            quit = true;
        }
        SDL_RenderPresent(renderer);
        SDL_Delay(16);
    }

    // Закрываем поток и сеть до возврата, чтобы система могла сразу завершить приложение.
    appClosing.store(true);
    work.close();
#ifdef __vita__
    curl_global_cleanup();
    network.close();
#endif
    if (icon)
        SDL_DestroyTexture(icon);
    if (background)
        SDL_DestroyTexture(background);
    SDL_DestroyTexture(fontTex);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    // Плагины начинают работать после перезагрузки, она же откроет новый Horizon.
    if (work.restart.load())
        restartConsole(true);
    return returnToHorizon();
}
