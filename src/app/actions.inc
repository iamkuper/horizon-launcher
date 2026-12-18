// Обработчики действий пользователя и запуска приложений.
#ifdef __vita__
// Плагины необязательны. Без них PS открывает LiveArea, а игра запускается с обычной анимацией.
const bool homePlugin = horizonLinked((const void *)horizonHomePoll);
const bool launchPlugin = horizonLinked((const void *)horizonLaunchCover);
{
    const unsigned *code = (const unsigned *)((uintptr_t)horizonHomePoll & ~(uintptr_t)3);
    char detail[64];
    std::snprintf(detail, sizeof detail, "home=%d launch=%d code=%08X %08X", homePlugin, launchPlugin,
                  code[0], code[1]);
    startupLog.mark("plugins", detail);
}
#endif
// Единая обработка открытия карточки. Магазин открывается внутри лаунчера, пакет передается очереди установки, остальные приложения запускаются через систему.
// Системное меню может открыться без запуска приложения из Horizon.
auto pauseDownloadsForSystemUi = [&]() {
#ifdef __vita__
    if (systemUiPausedDownloads)
        return;
    // Перед сном сеть может уже не отвечать, поэтому ждем недолго.
    const bool paused = updates.pauseForLaunch(1500);
    if (paused || !updates.installing()) {
        systemUiPausedDownloads = true;
        startupLog.mark("power.system_ui.downloads.paused", paused ? "" : "in_background");
    } else {
        // Установку нельзя прерывать. Не оставляем очередь на паузе после отказа.
        updates.resumeAfterLaunchFailure();
        startupLog.mark("power.system_ui.pause.deferred");
    }
#endif
};
auto resumeDownloadsFromSystemUi = [&]() {
#ifdef __vita__
    if (!systemUiPausedDownloads)
        return;
    systemUiPausedDownloads = false;
    updates.resumeAfterLaunchFailure();
    startupLog.mark("power.system_ui.downloads.resumed");
#endif
};

// Передает незавершенные загрузки плагину и возвращает их названия.
auto handOverDownloads = [&]() {
    return updates.handOver(
        [&](const UpdateJob &job) {
            auto it = std::find_if(apps.begin(), apps.end(),
                                   [&](const App &app) { return app.id == job.id; });
            return it == apps.end() ? job.title : displayAppTitle(*it);
        },
        settings.autoDownloadUpdates == autoOnCharge);
};
#ifdef __vita__
// Освобождает частоты и сеть, просит систему открыть приложение и завершает Horizon. Так плагин
// возврата видит его закрытие, а оболочка не спрашивает, закрыть ли приостановленный Horizon.
// Возвращается, только если система отказала.
auto requestAppLaunch = [&](const std::string &id) {
    clocks.restore();
    systemTimers.returnDim();
    systemTimers.returnSleep(); // Если запуск не удастся, главный цикл поставит свое время снова.
    // Блокировка главного потока могла остаться после остановки загрузки.
    if (powerSleepLock) {
        sceKernelPowerUnlock(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
        powerSleepLock = false;
    }
    traceAppTransition("launch.ftp.stop.begin");
    ftp.stop();
    webTransfer.stop();
    localName.stop();
    // Сервер останавливается в фоне. С живым сетевым потоком процесс закрывается медленно, и система
    // успевает спросить, закрыть ли Horizon. Поэтому дожидаемся до запроса.
    for (int i = 0; i < 200 && !ftp.stopFinished(); ++i)
        sceKernelDelayThread(10 * 1000);
    traceAppTransition("launch.ftp.stop.done", ftp.stopFinished() ? "" : "still running");
    std::string uri = "psgm:play?titleid=" + id;
    traceAppTransition("launch.request", uri.c_str());
    clocks.hurry();
    int result = sceAppMgrLaunchAppByUri(0x20000, uri.c_str());
    // Запрос принят: закрываемся сразу, ничего не записывая. Каждая запись на карту отнимает время
    // у закрытия.
    if (result >= 0)
        sceKernelExitProcess(0);
    clocks.restore();
    char launchResult[48];
    std::snprintf(launchResult, sizeof launchResult, "result=%08X", (unsigned)result);
    traceAppTransition("launch.result", launchResult);
    systemTimers.takeDim();
    return result;
};
#endif
auto launchApp = [&](int index) {
    if (updaterSetup.installing.load()) {
        announce("Wait for update to finish");
        return;
    }
    if (updates.installing()) {
        announce(tr("Wait for update to finish"));
        return;
    }
    if (uninstaller.running() && apps[index].id != storeId) {
        announce("Wait for deletion to finish");
        return;
    }
    const App &a = apps[index];
    if (a.id == storeId) {
        ensureStoreIntroIcon();
        storeOpen = true;
        storeInstalledIds = buildInstalledIds(apps);
        storeSearchFocused = false;
        storeKeyboardOpen = false;
        storeSelection = 0;
        storeScrollY = 0;
        storeNavRepeat = storeCategoryRepeat = 0;
        int side = selected < (int)cardSides.size() ? cardSides[selected] : cardSize;
        int x = selected < (int)cardPositions.size()
                    ? cardX - 4 + cardPositions[selected] - (int)scroll + 4
                    : cardX;
        int y = cardY + (cardSize - side) / 2;
        storeIntroFrom = {x, y, side, side};
        storeIntroStarted = SDL_GetTicks();
        storeIntroPhase = 1;
        return;
    }
    // Игровые данные не распакованы: вместо запуска повторяем распаковку.
    if (!a.isVpk && updates.isIncomplete(a.id)) {
        UpdateJob job;
        // Копии нужны: добавление карточки перемещает элементы apps.
        const std::string packageId = a.id, description = a.description;
        if (updates.enqueueIncomplete(packageId, job))
            trackStoreJob(job, description);
        else if (!updates.resumeDownload(job.id))
            announce(tr("Wait for update to finish"));
        return;
    }
    if (updates.isQueued(a.id)) {
        announce(tr("Wait for update to finish"));
        return;
    }
    if (a.isVpk) {
        if (updates.enqueuePackage(a)) {
            notice.clear();
            noticeUntil = 0;
        } else
            announce(tr("Could not install VPK"));
        return;
    }
    // Сохраняем прежнюю историю для отката, если системный запуск завершится ошибкой.
    LaunchHistory previous = launchHistory;
    bool recorded = false;
    if (a.id != storeId) {
        int64_t now = (int64_t)time(nullptr);
        uint64_t next = 0;
        for (const auto &row : launchHistory)
            next = std::max(next, row.second.order);
        if (now > 0 && next < UINT64_MAX) {
            auto updated = launchHistory;
            updated[a.id] = {now, next + 1};
            if (saveHistory(historyPath, updated)) {
                launchHistory = std::move(updated);
                recorded = true;
            } else
                announce("Could not save launch history");
        }
    }
#ifdef __vita__
    // Не передаем управление игре во время установки. Загрузку можно приостановить с сохранением состояния для последующего продолжения.
    traceAppTransition("launch.pause.begin", a.id.c_str());
    if (!updates.pauseForLaunch()) {
        traceAppTransition("launch.pause.failed", a.id.c_str());
        updates.resumeAfterLaunchFailure();
        if (recorded) {
            if (saveHistory(historyPath, previous))
                launchHistory = std::move(previous);
        }
        announce(tr("Wait for update to finish"));
        return;
    }
    traceAppTransition("launch.pause.complete", a.id.c_str());
    if (coverAsync)
        coverLoader.pauseAndWait();
    saveResumeSelection(resumePath, category, a.id);
    const bool countsAsGame = appCategory(a) != 5 && a.id != storeId;
    if (countsAsGame)
        savePlaySession(playSessionPath, a.id);
    // Во время игры очередь докачивает плагин Horizon Download.
    const std::vector<std::string> handedOver = handOverDownloads();
    // Метка для плагина Horizon Return: после этой игры он снова откроет Horizon.
    const char *returnMark = "ux0:data/Horizon/return.txt";
    sceIoMkdir("ux0:data/Horizon", 0777);
    if (FILE *f = std::fopen(returnMark, "w")) {
        std::fputs(a.id.c_str(), f);
        // Частоту держит тот же плагин. Adrenaline управляет ею сам.
        const bool clocked = a.id != "PSPEMUCFW" && a.id.compare(0, 4, "NPXS") != 0;
        // Программам сеть может быть нужна, поэтому ее отключаем только в играх.
        std::fprintf(f, " %d %d", clocked ? settings.gameClock : (int)gameClockOff,
                     countsAsGame ? settings.gameRadio : (int)gameRadioOn);
        std::fclose(f);
    }
    // Картинки меню поверх игры. У Adrenaline по кнопке PS свое меню.
    const char *menuArtPath = "ux0:data/Horizon/menu.bin";
    std::remove(menuArtPath);
    if (a.id != "PSPEMUCFW") {
        const std::vector<uint8_t> art =
            GameMenu::build(a.id, displayAppTitle(a), decodeCoverSurface(a), handedOver);
        if (FILE *f = art.empty() ? nullptr : std::fopen(menuArtPath, "wb")) {
            const bool written = std::fwrite(art.data(), 1, art.size(), f) == art.size();
            if (std::fclose(f) != 0 || !written)
                std::remove(menuArtPath);
        }
    }
    traceAppTransition("launch.menu.ready", a.id.c_str());
    // Вместо анимации LiveArea показываем черный экран. Системные приложения рисуют иначе, их не трогаем.
    if (launchPlugin && a.id.compare(0, 4, "NPXS") != 0) {
        char detail[24];
        std::snprintf(detail, sizeof detail, "%d", horizonLaunchCover(10000));
        traceAppTransition("launch.cover", detail);
    }
    const int result = requestAppLaunch(a.id);
    if (launchPlugin)
        horizonLaunchCover(0);
    std::remove(returnMark);
    UpdateService::takeBack();
    updates.resumeAfterLaunchFailure();
    std::remove(resumePath);
    if (countsAsGame)
        std::remove(playSessionPath);
    if (coverAsync)
        coverLoader.resume();
    if (recorded) {
        if (saveHistory(historyPath, previous))
            launchHistory = std::move(previous);
        else
            announce("Could not restore launch history");
    }
    char msg[80];
    snprintf(msg, sizeof msg, "LAUNCH ERROR %08X", (unsigned)result);
    announce(msg);
    return;
#else
    announce("PREVIEW: " + a.title);
#endif
    if (recorded) {
        refresh();
        auto it = std::find(visible.begin(), visible.end(), index);
        if (it != visible.end())
            selected = (int)(it - visible.begin());
    }
};
auto launch = [&]() {
    if (!visible.empty())
        launchApp(visible[selected]);
};
// Главная кнопка страницы релиза.
auto storePrimaryAction = [&]() {
    if (storeDetail < 0)
        return;
    const StoreAction action = storeAction().first;
    App *app = storeInstalledApp();
    if (action == StoreAction::open && app)
        launchApp((int)(app - apps.data()));
    else if (action == StoreAction::update && app)
        queueUpdate(*app);
    else if (action != StoreAction::busy)
        installStoreDetail();
};
auto moveStoreSelection = [&](int dx, int dy) {
    if (storeFiltered.empty())
        return;
    int next = storeSelection;
    if (dx) {
        int col = storeSelection % storeGridColumns;
        if ((dx < 0 && col > 0) || (dx > 0 && col < storeGridColumns - 1))
            next += dx;
    } else if (dy)
        next += dy * storeGridColumns;
    if (next < 0 || next >= (int)storeFiltered.size())
        return;
    storeSelection = next;
    if (dy) {
        int row = storeSelection / storeGridColumns;
        storeScrollY = row * (float)storeCardStepY;
    } else {
        int row = storeSelection / storeGridColumns;
        float top = row * (float)storeCardStepY, bottom = top + storeCardH;
        float innerHeight = storeListViewH - 2 * storeGridPadY;
        if (top < storeScrollY)
            storeScrollY = top;
        if (bottom > storeScrollY + innerHeight)
            storeScrollY = bottom - innerHeight;
    }
};

bool categoryPicker = false, settingsOpen = false, aboutOpen = false;
bool configureOpen = false, renameOpen = false, renameReplace = false, renameImeSeen = false;
int configureChoice = 0;
enum class ConfigureItem { category, rename, hide, uninstall };
std::vector<ConfigureItem> configureItems;
constexpr int configureRowsY = 138, configureRowStep = 44;
bool uninstallConfirm = false;
enum class PluginDialog { none, offer, restart, remove };
PluginDialog pluginDialog = previewPluginDialog ? (PluginDialog)previewPluginDialog : PluginDialog::none;
bool pluginRestart = false, pluginRival = previewPluginDialog > 0;
Uint32 renameStarted = 0;
std::string configureId, renameDraft;
std::shared_ptr<AppSizeJob> configureSize;
bool fullResetConfirm = false, fullResetRequested = false, restartRequested = false,
     exitRequested = false;
int settingsChoice = 0;
int categoryChoice = 0, categoryItem = -1;

// Экран загрузок. Выбор храним по ID: список меняется, пока экран открыт.
bool downloadsOpen = false;
std::string downloadsSelected;
int downloadsChoice = 0;
constexpr int downloadsTop = 130, downloadsStep = 66, downloadsRows = 5;
auto taskTitle = [&](const DownloadTask &task) {
    auto it = std::find_if(apps.begin(), apps.end(), [&](const App &a) { return a.id == task.id; });
    return it == apps.end() ? task.title : displayAppTitle(*it);
};
auto taskState = [&](const DownloadTask &task) -> std::string {
    switch (task.state) {
    case DownloadTask::downloading:
        return russianUi ? "Загрузка" : "Downloading";
    case DownloadTask::installing:
        return russianUi ? "Установка" : "Installing";
    case DownloadTask::unpacking:
        return russianUi ? "Распаковка данных" : "Unpacking data";
    case DownloadTask::paused:
        return russianUi ? "На паузе" : "Paused";
    default:
        return russianUi ? "В очереди" : "Queued";
    }
};
auto formatSpeed = [&](double bytesPerSecond) {
    char value[32];
    const double megabytes = bytesPerSecond / (1024. * 1024.);
    if (megabytes >= 1.)
        std::snprintf(value, sizeof value, "%.1f ", megabytes);
    else
        std::snprintf(value, sizeof value, "%.0f ", bytesPerSecond / 1024.);
    std::string result = value;
    if (russianUi)
        std::replace(result.begin(), result.end(), '.', ',');
    return result + (megabytes >= 1. ? (russianUi ? "МБ/с" : "MB/s") : (russianUi ? "КБ/с" : "KB/s"));
};
// Принятый объём: мегабайты целыми, гигабайты с десятыми.
auto formatReceived = [&](uint64_t bytes) {
    char value[32];
    const bool large = bytes >= (1ull << 30);
    std::snprintf(value, sizeof value, large || bytes < (10ull << 20) ? "%.1f " : "%.0f ",
                  bytes / (large ? 1073741824. : 1048576.));
    std::string result = value;
    if (russianUi)
        std::replace(result.begin(), result.end(), '.', ',');
    return result + (large ? (russianUi ? "ГБ" : "GB") : (russianUi ? "МБ" : "MB"));
};
// Возвращает задания и поправляет выбор, если выбранное задание завершилось.
auto downloadTasks = [&]() {
    auto tasks = updates.tasks();
    // Пакеты, которые компьютер передаёт по FTP, стоят первыми.
    std::vector<DownloadTask> received;
    for (const auto &file : ftp.packages) {
        DownloadTask task;
        const size_t slash = file.path.find_last_of('/');
        task.id = "ftp:" + file.path;
        task.title = file.path.substr(slash == std::string::npos ? 0 : slash + 1);
        task.path = slash == std::string::npos ? "" : file.path.substr(0, slash);
        task.state = DownloadTask::receiving;
        task.received = file.bytes;
        task.bytesPerSecond = file.bytesPerSecond;
        received.push_back(std::move(task));
    }
    if (webTransfer.receiving) {
        const WebTransfer::Progress file = webTransfer.progress();
        DownloadTask task;
        task.id = "web:" + file.name;
        task.title = file.name;
        task.path = WebTransfer::directory();
        task.state = DownloadTask::receiving;
        task.received = file.received;
        task.total = file.total;
        task.bytesPerSecond = file.bytesPerSecond;
        received.push_back(std::move(task));
    }
    tasks.insert(tasks.begin(), received.begin(), received.end());
    auto it = std::find_if(tasks.begin(), tasks.end(),
                           [&](const DownloadTask &task) { return task.id == downloadsSelected; });
    if (it != tasks.end())
        downloadsChoice = (int)(it - tasks.begin());
    downloadsChoice = std::max(0, std::min(downloadsChoice, (int)tasks.size() - 1));
    downloadsSelected = tasks.empty() ? "" : tasks[downloadsChoice].id;
    return tasks;
};
auto downloadsFirstRow = [&]() {
    return std::max(0, downloadsChoice - downloadsRows + 1);
};
struct DownloadsFooter {
    int pause = -1, cancel = -1, back = 50;
};
auto taskPauseLabel = [&](const DownloadTask &task) {
    return tr(task.state == DownloadTask::paused ? "Resume download" : "Pause download");
};
auto downloadsFooter = [&](const std::vector<DownloadTask> &tasks) {
    DownloadsFooter footer;
    if (tasks.empty())
        return footer;
    const DownloadTask &task = tasks[downloadsChoice];
    if (task.canPause || task.state == DownloadTask::paused) {
        footer.pause = footer.back;
        footer.back += 25 + textWidth(taskPauseLabel(task), 15) + 34;
    }
    if (task.canCancel) {
        footer.cancel = footer.back;
        footer.back += 25 + textWidth(tr("Cancel"), 15) + 34;
    }
    return footer;
};
// Иконки экрана загрузок. Живут, пока экран открыт.
struct TaskIcon {
    SDL_Texture *texture = nullptr;
    // Иконка релиза, которую готовит фоновый загрузчик магазина.
    std::string url, path, releaseId;
    size_t catalogSize = 0;
    bool searched = false;
};
std::map<std::string, TaskIcon> taskIcons;
auto clearTaskIcons = [&]() {
    for (auto &entry : taskIcons)
        if (entry.second.texture)
            SDL_DestroyTexture(entry.second.texture);
    taskIcons.clear();
};
auto taskIcon = [&](const std::string &id) -> SDL_Texture * {
    TaskIcon &icon = taskIcons[id];
    // Каталог может загрузиться позже экрана, тогда ищем еще раз.
    if (!icon.texture && icon.path.empty() &&
        (!icon.searched || icon.catalogSize != storeReleases.size())) {
        icon.searched = true;
        icon.catalogSize = storeReleases.size();
        auto app = std::find_if(apps.begin(), apps.end(), [&](const App &a) { return a.id == id; });
        if (app != apps.end())
            if (SDL_Surface *surface = decodeCoverSurface(*app)) {
                icon.texture = SDL_CreateTextureFromSurface(renderer, surface);
                SDL_FreeSurface(surface);
                if (icon.texture)
                    SDL_SetTextureScaleMode(icon.texture, SDL_ScaleModeLinear);
            }
        if (!icon.texture)
            for (const StoreRelease &release : storeReleases)
                if (!release.icon.empty() &&
                    (release.id == id || UpdateService::storeJobId(release.id) == id)) {
                    icon.url = release.icon;
                    icon.path = storeIconCachePath(storeAssetDir, release);
                    icon.releaseId = release.id;
                    break;
                }
    }
    if (!icon.texture && !icon.path.empty())
        storeIconLoader.request(icon.url, icon.path, icon.releaseId, storeTitleIconSize,
                                storeTitleIconSize, 4);
    return icon.texture;
};
// Плашка текущей задачи. Поверх диалогов и клавиатуры ее не показываем.
struct DownloadPlate {
    SDL_Rect box{0, 0, 0, 0};
    std::string label;
};
// Плашка стоит в одной строке с подсказками, поэтому отрисовка запоминает их правый край
// и место плашки, а нажатие проверяет то, что видно на экране.
int footerRight = 0;
constexpr int plateKeySize = 36;
SDL_Rect downloadPlateBox{0, 0, 0, 0};
// Экран «Передача через браузер» внутри настроек.
bool transferOpen = false;
auto downloadsAvailable = [&]() {
    return !downloadsOpen && !configureOpen && !renameOpen && !uninstallConfirm &&
           !fullResetConfirm && !categoryPicker && !aboutOpen && !storeIntroPhase &&
           !storeKeyboardOpen && cancelConfirmId.empty() && pluginDialog == PluginDialog::none;
};
auto downloadPlate = [&]() {
    DownloadPlate plate;
    if (!downloadsAvailable())
        return plate;
    const auto tasks = updates.tasks();
    // Одни только загрузки на паузе место на экране не занимают.
    const bool noDownloads = tasks.empty() || tasks[0].state == DownloadTask::paused;
    const int frameWidth = 12 + 10 + plateKeySize + 8;
    if (noDownloads && webTransfer.receiving) {
        const WebTransfer::Progress file = webTransfer.progress();
        const std::string tail = " · " + formatSpeed(file.bytesPerSecond);
        plate.label = russianUi ? "Приём" : "Receiving";
        const int room = 910 - footerRight - 20 - frameWidth - textWidth(plate.label + " · " + tail, 13);
        if (room >= 50)
            plate.label += " · " + fitTextToWidth(file.name, 13, std::min(190, room));
        plate.label += tail;
        const int width = textWidth(plate.label, 13) + frameWidth;
        plate.box = {910 - width, 496, width, 28};
        return plate;
    }
    if (noDownloads && ftp.receiving) {
        const std::string speed = formatSpeed(ftp.receiveSpeed);
        plate.label = (russianUi ? "FTP загрузка · " : "FTP upload · ") + speed;
        if (footerRight + 20 + textWidth(plate.label, 13) + frameWidth > 910)
            plate.label = "FTP · " + speed;
        const int width = textWidth(plate.label, 13) + frameWidth;
        plate.box = {910 - width, 496, width, 28};
        return plate;
    }
    if (noDownloads)
        return plate;
    const DownloadTask &task = tasks[0];
    // Название сокращаем до свободного места, а если его почти нет, убираем.
    auto withTitle = [&](const std::string &label) {
        const int room = 910 - footerRight - 20 - frameWidth - textWidth(label + " · ", 13);
        return room < 50 ? label
                         : label + " · " + fitTextToWidth(taskTitle(task), 13, std::min(190, room));
    };
    if (task.state == DownloadTask::downloading) {
        plate.label = russianUi ? "Идёт загрузка" : "Downloading";
        if (task.total) {
            // Обе величины показываем в единицах полного размера.
            const bool large = task.total >= (1ull << 30);
            const double unit = large ? (double)(1ull << 30) : (double)(1ull << 20);
            char size[64];
            std::snprintf(size, sizeof size, large || task.total < (10ull << 20) ? "%.1f / %.1f " : "%.0f / %.0f ",
                          std::min(task.received, task.total) / unit, task.total / unit);
            std::string amount = std::string(size) + (large ? (russianUi ? "ГБ" : "GB") : (russianUi ? "МБ" : "MB"));
            if (russianUi)
                std::replace(amount.begin(), amount.end(), '.', ',');
            const std::string full = plate.label + " · " + amount;
            // Рядом с длинными подсказками кнопок оставляем только размер.
            const bool fits = footerRight + 20 + textWidth(full, 13) + frameWidth <= 910;
            plate.label = fits ? full : amount;
        }
    } else if (task.state == DownloadTask::installing) {
        plate.label = withTitle(russianUi ? "Установка" : "Installing");
    } else if (task.state == DownloadTask::unpacking) {
        plate.label = withTitle(russianUi ? "Распаковка" : "Unpacking");
    } else {
        plate.label = russianUi ? "Загрузка в очереди" : "Download queued";
    }
    const int width = textWidth(plate.label, 13) + frameWidth;
    plate.box = {910 - width, 496, width, 28};
    return plate;
};
auto downloadsPause = [&]() {
    const auto tasks = downloadTasks();
    if (tasks.empty())
        return;
    const DownloadTask &task = tasks[downloadsChoice];
    if (task.state == DownloadTask::paused)
        updates.resumeDownload(task.id);
    else if (task.canPause)
        updates.pauseDownload(task.id);
};
auto downloadsCancel = [&]() {
    const auto tasks = downloadTasks();
    if (!tasks.empty() && tasks[downloadsChoice].canCancel)
        askCancelDownload(tasks[downloadsChoice].id, taskTitle(tasks[downloadsChoice]));
};
auto downloadsMove = [&](int direction) {
    const auto tasks = downloadTasks();
    if (tasks.empty())
        return;
    downloadsChoice = std::max(0, std::min((int)tasks.size() - 1, downloadsChoice + direction));
    downloadsSelected = tasks[downloadsChoice].id;
};
// Экран «Все приложения» внутри настроек.
bool appListOpen = false, appListSorted = false, appListKeepChoice = false;
std::vector<AppListRow> appList;
int appListChoice = 0, appListFirst = 0;
int appListDragY = -1, appListDragFirst = 0;
bool appListDragged = false;
DirectionRepeat appListRepeat;
constexpr int appListTop = 130, appListStep = 60, appListRows = 6;
auto appListActive = [&]() {
    return appListOpen && settingsOpen && !downloadsOpen && !uninstallConfirm && cancelConfirmId.empty();
};
auto findApp = [&](const std::string &id) -> const App * {
    auto it = std::find_if(apps.begin(), apps.end(), [&](const App &a) { return a.id == id; });
    return it == apps.end() ? nullptr : &*it;
};
auto clampAppList = [&](bool followChoice) {
    const int count = (int)appList.size();
    appListChoice = std::max(0, std::min(appListChoice, count - 1));
    if (followChoice)
        appListFirst = std::max(appListChoice - appListRows + 1, std::min(appListFirst, appListChoice));
    appListFirst = std::max(0, std::min(appListFirst, count - appListRows));
    if (!followChoice)
        appListChoice = std::max(appListFirst, std::min(appListChoice, appListFirst + appListRows - 1));
};
auto moveAppList = [&](int direction) {
    appListKeepChoice = true;
    appListChoice += direction;
    clampAppList(true);
};
// Забирает посчитанные размеры. Когда известны все, один раз ставит самые большие вверх.
auto updateAppList = [&]() {
    bool all = true;
    for (AppListRow &row : appList) {
        row.measured = appSizes.get(row.id, row.bytes);
        all = all && row.measured;
    }
    if (!all || appListSorted || appList.empty())
        return;
    appListSorted = true;
    const std::string chosen = appList[appListChoice].id;
    std::stable_sort(appList.begin(), appList.end(),
                     [](const AppListRow &a, const AppListRow &b) { return a.bytes > b.bytes; });
    // Если список еще не листали, показываем начало.
    if (appListKeepChoice)
        for (size_t i = 0; i < appList.size(); ++i)
            if (appList[i].id == chosen)
                appListChoice = (int)i;
    clampAppList(true);
};
auto buildAppList = [&]() {
    const std::string chosen = appList.empty() ? "" : appList[appListChoice].id;
    appListKeepChoice = !chosen.empty();
    appList.clear();
    std::deque<AppSizeLoader::Job> jobs;
    std::vector<std::pair<std::string, const App *>> sorted;
    for (const App &app : apps)
        if (!app.isVpk && app.id != storeId && !isOwnTitle(app.id) && !isSystemApplication(app))
            sorted.push_back({foldTitle(displayAppTitle(app)), &app});
    std::sort(sorted.begin(), sorted.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });
    for (const auto &entry : sorted) {
        const App &app = *entry.second;
        AppListRow row;
        row.id = app.id;
        row.title = displayAppTitle(app);
        row.date = formatStoreDate(appInstallDate(app), russianUi);
        if (app.id == chosen)
            appListChoice = (int)appList.size();
        appList.push_back(std::move(row));
        jobs.push_back({app.id, appDataPaths(app)});
    }
    appListSorted = false;
    clampAppList(true);
    appSizes.request(std::move(jobs));
    updateAppList();
};
auto openAppList = [&]() {
    appList.clear();
    appListChoice = appListFirst = 0;
    appListDragY = -1;
    appListRepeat.direction = 0;
    storageInfo = readStorageInfo();
    appListOpen = true;
    buildAppList();
};
auto closeAppList = [&]() {
    appListOpen = false;
    appSizes.cancel();
};
auto appListCanDelete = [&]() {
    if (appList.empty())
        return false;
    const App *app = findApp(appList[appListChoice].id);
    return app && canUninstall(*app);
};
auto askAppListDelete = [&]() {
    if (!appListCanDelete())
        return;
    if (uninstaller.running()) {
        announce("Wait for deletion to finish");
        return;
    }
    configureId = appList[appListChoice].id;
    uninstallConfirm = true;
};
auto openTransfer = [&]() {
    transferOpen = true;
    lastInput = SDL_GetTicks();
};
int settingsPage = std::min(previewSettingsPage, (int)settingsGroupCount), settingsGroupChoice = 0;
settingsOpen = settingsPage > 0;
auto selectedSetting = [&]() {
    if (settingsPage == 0)
        return -1;
    const SettingGroup &group = settingsGroups[settingsPage - 1];
    if (settingsChoice < 0 || settingsChoice >= group.count)
        return -1;
    return group.rows[settingsChoice];
};
auto openSettings = [&]() {
    settingsOpen = true;
    settingsPage = 0;
    settingsChoice = settingsGroupChoice;
};
auto openCategory = [&]() {
    if (visible.empty())
        return;
    categoryItem = visible[selected];
    auto it = categoryOverrides.find(apps[categoryItem].id);
    categoryChoice = it == categoryOverrides.end() ? 0 : it->second;
    categoryPicker = true;
};
auto openConfigure = [&]() {
    if (visible.empty())
        return;
    const App &app = apps[visible[selected]];
    configureId = app.id;
    configureChoice = 0;
    configureItems = {ConfigureItem::category, ConfigureItem::rename};
    if (app.id != storeId)
        configureItems.push_back(ConfigureItem::hide);
    if (canUninstall(app))
        configureItems.push_back(ConfigureItem::uninstall);
    configureSize = startAppSize(app);
    configureOpen = true;
};
auto closeRename = [&](bool save) {
    SDL_StopTextInput();
    renameOpen = false;
    if (!save)
        return;
    auto names = customNames;
    if (renameDraft.empty())
        names.erase(configureId);
    else
        names[configureId] = renameDraft;
    if (saveCustomNames(customNamesPath, names))
        customNames = std::move(names), refreshActivityOrder();
    else
        announce("Could not save name");
};
auto confirmUninstall = [&]() {
    uninstallConfirm = false;
    auto it = std::find_if(apps.begin(), apps.end(),
                           [&](const App &app) { return app.id == configureId; });
    if (it == apps.end())
        return;
    if (updates.isQueued(it->id) || updates.isQueued(UpdateService::storeJobId(it->id))) {
        announce("Wait for update to finish");
        return;
    }
    appSizes.forget(configureId);
#ifdef __vita__
    announce(uninstaller.running()      ? "Wait for deletion to finish"
             : uninstaller.start(*it) ? "Deleting..."
                                        : "Could not delete application");
#else
    announce("Deletion is available on Vita");
#endif
};
auto toggleHidden = [&]() {
    const bool hide = !hiddenApps.count(configureId);
    if (!setHidden(configureId, hide)) {
        announce("Could not save hidden applications");
        return;
    }
    // Остаемся на том же месте списка: refresh поправит выбор, если карточка была последней.
    refresh();
    layoutReset = true;
    announce(hide ? "Application hidden. Settings can show it" : "Application is visible again");
};
auto configureAction = [&]() {
    const ConfigureItem item = configureItems[configureChoice];
    if (item == ConfigureItem::category) {
        configureOpen = false;
        openCategory();
    } else if (item == ConfigureItem::uninstall) {
        configureOpen = false;
        uninstallConfirm = true;
    } else if (item == ConfigureItem::hide) {
        configureOpen = false;
        toggleHidden();
    } else {
        configureOpen = false;
        renameOpen = true;
        renameDraft = displayAppTitle(apps[visible[selected]]);
        renameReplace = true;
        renameImeSeen = false;
        renameStarted = SDL_GetTicks();
        SDL_StartTextInput();
    }
};
auto saveCategory = [&]() {
    if (categoryItem < 0)
        return;
    auto updated = categoryOverrides;
    if (categoryChoice == 0)
        updated.erase(apps[categoryItem].id);
    else
        updated[apps[categoryItem].id] = categoryChoice;
    if (!saveCategories(categoriesPath, updated)) {
        announce("Could not save category");
        return;
    }
    categoryOverrides = std::move(updated);
    categoryPicker = false;
    announce("Category updated");
    refresh();
};

SDL_GameController *pad = nullptr;
for (int i = 0; i < SDL_NumJoysticks(); i++)
    if (SDL_IsGameController(i)) {
        pad = SDL_GameControllerOpen(i);
        break;
    }
bool quit = false;
int frame = 0, resultCode = 0;
DirectionRepeat keyRepeat, padRepeat;
DirectionRepeat stickRepeat;
int stickDirection = 0, stickContext = 0;
DeviceStatus deviceStatus;
if (testStorePreview) {
    storeOpen = true;
    storeInstalledIds = buildInstalledIds(apps);
    storeSelection = 0;
    storeScrollY = 0;
    storeSearchFocused = true;
#ifndef __vita__
    SDL_StartTextInput();
#endif
}
#ifndef __vita__
deviceStatus = readDeviceStatus();
#endif
auto autoUpdateAllowed = [&](int mode) {
    return mode == autoOn || (mode == autoOnCharge && deviceStatus.powerOnline);
};
auto queueAvailableUpdates = [&]() {
    const bool download = autoUpdateAllowed(settings.autoDownloadUpdates),
               install = autoUpdateAllowed(settings.autoInstallUpdates);
    // Пока открыты настройки, ждем: после выхода из них проверка повторится.
    if (settingsOpen || deviceStatus.network != 1 || (!download && !install))
        return;
    for (const App &app : apps)
        if (hasAvailableUpdate(app) && !app.latestVpkUrl.empty() && !updates.hasFailedUpdate(app) &&
            (updates.hasDownloadedUpdate(app) ? install : download))
            // Разрешена ли установка, очередь проверит еще раз, когда файл скачается.
            updates.enqueue(app, settings.autoInstallUpdates != autoOff, true);
};
// FTP, включённый со страницы в браузере, работает до выхода из Horizon и настройку не меняет.
bool ftpForSession = false;
Uint32 ftpWokenAt = 0;
auto ftpEnabled = [&]() { return settings.values[8] || ftpForSession; };
// Иконка задания для страницы: обложка приложения, а пока ее нет - картинка из каталога.
struct WebIcon {
    bool ready = false;
    Uint32 checkedAt = 0;
    std::string link;
};
std::map<std::string, WebIcon> webIcons;
auto webIcon = [&](const std::string &id) {
    WebIcon &icon = webIcons[id];
    const Uint32 now = SDL_GetTicks();
    if (icon.ready || (icon.checkedAt && now - icon.checkedAt < 5000))
        return icon.link;
    icon.checkedAt = std::max(1u, now);
    auto app = std::find_if(apps.begin(), apps.end(), [&](const App &a) { return a.id == id; });
    if (app != apps.end())
        if (SDL_Surface *surface = decodeCoverSurface(*app)) {
            std::vector<char> data((size_t)surface->w * surface->h * 4 + 1024);
            SDL_RWops *memory = SDL_RWFromMem(data.data(), (int)data.size());
            if (memory && SDL_SaveBMP_RW(surface, memory, 0) == 0) {
                webTransfer.setIcon(id, std::string(data.data(), (size_t)SDL_RWtell(memory)));
                icon.link = "/icon/" + id;
                icon.ready = true;
            }
            if (memory)
                SDL_RWclose(memory);
            SDL_FreeSurface(surface);
        }
    if (icon.link.empty())
        for (const StoreRelease &release : storeReleases)
            if (release.icon.rfind("https://", 0) == 0 &&
                (release.id == id || UpdateService::storeJobId(release.id) == id)) {
                icon.link = release.icon;
                break;
            }
    return icon.link;
};
// Состояние приставки для страницы в браузере.
auto webStatus = [&]() {
    auto quoted = WebTransfer::quoted;
    std::string json = "{\"version\":" + quoted(appVersion) +
                       ",\"free\":" + std::to_string(storageInfo.valid ? storageInfo.freeBytes : 0) +
                       ",\"space\":" + std::to_string(storageInfo.valid ? storageInfo.totalBytes : 0) +
                       ",\"ftp\":{\"on\":" + (ftp.running ? "true" : "false") +
                       ",\"ip\":" + quoted(ftp.boundIp) +
                       ",\"port\":1337},\"tasks\":[";
    bool first = true;
    std::set<std::string> shown;
    for (const auto &task : downloadTasks()) {
        // Ход отправки из браузера страница показывает сама.
        if (task.id.rfind("web:", 0) == 0)
            continue;
        const char *state = task.state == DownloadTask::downloading  ? "downloading"
                            : task.state == DownloadTask::installing ? "installing"
                            : task.state == DownloadTask::unpacking  ? "unpacking"
                            : task.state == DownloadTask::paused     ? "paused"
                            : task.state == DownloadTask::receiving  ? "receiving"
                                                                     : "waiting";
        json += std::string(first ? "" : ",") + "{\"id\":" + quoted(task.id) +
                ",\"title\":" + quoted(taskTitle(task)) + ",\"icon\":" +
                quoted(task.state == DownloadTask::receiving ? "" : webIcon(task.id)) +
                ",\"state\":\"" + state +
                "\",\"received\":" + std::to_string(task.received) +
                ",\"total\":" + std::to_string(task.total) +
                ",\"speed\":" + std::to_string((uint64_t)task.bytesPerSecond) + "}";
        first = false;
        shown.insert(task.id);
    }
    webTransfer.keepIcons(shown);
    for (auto it = webIcons.begin(); it != webIcons.end();)
        it = shown.count(it->first) ? std::next(it) : webIcons.erase(it);
    return json + "]}";
};
if (ftpEnabled() && deviceStatus.network == 1)
    ftp.update(deviceStatus);
if (transferPreview) {
    ftp.uploading = true;
    ftp.bytesPerSecond = 2.4 * 1024 * 1024;
}
Uint32 nextStatusUpdate = SDL_GetTicks() + 100;
Uint32 idleTestStart = SDL_GetTicks() + 500;
int idleTestFrames = 0;
bool firstRender = true, noticeWasVisible = false, firstDeviceStatusLogged = false,
     firstUiPresentLogged = false;
int64_t displayedMinute = -1;
int displayedChargePhase = -1;
bool dimRedrawPending = false, lastPresentedDimmed = false;
int64_t presentStartUs = 0; // Начало прошлого вывода кадра, микросекунды.
bool wasDimmed = false, wakeInjected = false, ftpRestartPending = false, wakeFramePending = false,
     idleDisplayOff = false;
Uint32 idleBlackStarted = 0;
Uint32 wakeInputAt = 0, previousLoopTick = SDL_GetTicks();
int prevSyncFrame = -1;

#ifdef __vita__
// Снимает ожидание сна. Обычно это делает системное событие, но оно приходит не всегда:
// без запасного пути экран остался бы погашенным и не реагировал на кнопки.
auto leavePowerSuspend = [&](const char *reason) {
    if (!powerSuspended)
        return;
    powerSuspended = false;
    char detail[48];
    std::snprintf(detail, sizeof detail, "%s %u ms", reason, SDL_GetTicks() - powerSuspendedAt);
    startupLog.release(true);
    startupLog.mark("power.suspend.left", detail);
    clocks.restore();
    if (!storeKeyboardOpen && !renameOpen)
        resumeDownloadsFromSystemUi();
    ftpRestartPending = true;
};
#endif

// Останавливаем приложение штатно, чтобы потоки закрыли файлы до удаления данных.
auto confirmFullReset = [&]() {
    ftp.sample();
    if (ftp.uploading || webTransfer.receiving || updates.busy() || uninstaller.running()) {
        fullResetConfirm = false;
        announce("Wait for background transfers");
        return;
    }
    fullResetConfirm = false;
    fullResetRequested = true;
    quit = true;
};

// Строка «Версия» показывает доступный релиз и ход его загрузки.
auto selfUpdateLabel = [&]() -> std::string {
    if (!selfUpdateAvailable(selfRelease))
        return appVersion;
    const std::string &version = selfRelease.version;
    if (updaterInstalled || !selfRelease.updaterUrl.empty()) {
        if (updaterLaunchPending)
            return tr("Preparing the update");
        return std::string(appVersion) + (russianUi ? " - Установить " : " - Install ") + version;
    }
    if (updates.isManuallyPaused(selfTitleId))
        return version + ": " + tr("Download paused");
    if (updates.isQueued(selfTitleId)) {
        UpdateProgress p = updates.snapshot();
        std::string label = (russianUi ? "Загрузка " : "Downloading ") + version;
        if (p.id == selfTitleId && p.total)
            label += ": " + std::to_string((int)(p.received * 100 / p.total)) + "%";
        return label;
    }
    if (selfPackageReady)
        return version + (russianUi ? " в ux0:vpk, установите через VitaShell"
                                    : " is in ux0:vpk, install it with VitaShell");
    return std::string(appVersion) + (russianUi ? " - Скачать " : " - Download ") + version;
};
auto downloadSelfUpdate = [&]() {
    if (!selfUpdateAvailable(selfRelease) || selfPackageReady ||
        updates.resumeDownload(selfTitleId) || updates.isQueued(selfTitleId))
        return;
    App self;
    self.id = selfTitleId;
    self.title = "Horizon";
    self.version = appVersion;
    self.latestVersion = selfRelease.version;
    self.latestVpkUrl = selfRelease.url;
    if (!updates.enqueue(self, false))
        announce("Could not queue update");
};
// Передает управление Horizon Updater: он закроет Horizon, обновит его и вернет обратно.
auto launchUpdater = [&]() {
    updaterLaunchPending = false;
    ftp.sample();
    if (ftp.uploading || webTransfer.receiving) {
        announce(webTransfer.receiving ? "Wait for background transfers" : "Wait for FTP transfer");
        return;
    }
    if (uninstaller.running()) {
        announce("Wait for deletion to finish");
        return;
    }
#ifdef __vita__
    if (!updates.pauseForLaunch()) {
        updates.resumeAfterLaunchFailure();
        announce("Wait for update to finish");
        return;
    }
    if (coverAsync)
        coverLoader.pauseAndWait();
    requestAppLaunch(updaterTitleId);
    updates.resumeAfterLaunchFailure();
    if (coverAsync)
        coverLoader.resume();
    if (ftpEnabled())
        ftp.update(deviceStatus);
    announce("Could not start Horizon Updater");
#else
    announce("Horizon Updater is available on Vita");
#endif
};
auto installSelfUpdate = [&]() {
    if (updaterLaunchPending)
        return;
    if (!selfUpdateAvailable(selfRelease)) {
        if (deviceStatus.network != 1) {
            announce("No internet connection");
            return;
        }
        // Проверка могла уже идти в фоне, тогда ждем ее ответа.
        selfCheckManual = selfUpdateCheck.thread || selfUpdateCheck.start();
        announce(selfCheckManual ? "Checking for updates" : "Could not check for updates");
        return;
    }
    if (!updaterInstalled && selfRelease.updaterUrl.empty()) {
        // В релизе нет Updater: сохраняем VPK для установки через VitaShell.
        downloadSelfUpdate();
        return;
    }
    if (deviceStatus.network != 1) {
        announce("No internet connection");
        return;
    }
    if (updaterCurrent || selfRelease.updaterUrl.empty()) {
        launchUpdater();
        return;
    }
    if (updaterSetup.running() || updaterSetup.start(selfRelease))
        updaterLaunchPending = true;
    else
        announce("Could not start Horizon Updater");
};

// Плагин возврата узнает о запуске вместе с приставкой по файлу. Сверяем его и при старте:
// полный сброс возвращает настройку к значению по умолчанию.
auto applyStartAtBoot = [&]() {
#ifdef __vita__
    const char *mark = "ux0:data/Horizon/start_at_boot";
    // Плагин оставил отметку: в прошлый раз система зависла, открывая Horizon.
    if (sceIoRemove("ux0:data/Horizon/start_at_boot.failed") >= 0 && settings.startAtBoot) {
        settings.startAtBoot = 0;
        saveSettings(settingsPath, settings);
        announce("Start with the console was turned off after a failure");
    }
    SceIoStat stat{};
    if ((sceIoGetstat(mark, &stat) >= 0) == (settings.startAtBoot != 0))
        return true;
    if (!settings.startAtBoot)
        return sceIoRemove(mark) >= 0;
    sceIoMkdir("ux0:data/Horizon", 0777);
    FILE *f = std::fopen(mark, "w");
    return f && std::fclose(f) == 0;
#else
    return true;
#endif
};
applyStartAtBoot();
#ifdef __vita__
// Частоту могли сменить в меню поверх игры, тогда плагин возврата оставил новое значение.
{
    const char *changed = "ux0:data/Horizon/game_clock";
    int value = -1;
    if (FILE *f = std::fopen(changed, "r")) {
        if (std::fscanf(f, "%d", &value) != 1)
            value = -1;
        std::fclose(f);
    }
    if (value >= 0 && value < gameClockModes && value != settings.gameClock) {
        settings.gameClock = value;
        saveSettings(settingsPath, settings);
    }
    sceIoRemove(changed);
}
#endif
// Можно ли сейчас закрыть Horizon. Останавливает загрузки, они продолжатся при следующем запуске.
auto prepareExit = [&]() {
    ftp.sample();
    if (ftp.uploading || webTransfer.receiving) {
        announce(webTransfer.receiving ? "Wait for background transfers" : "Wait for FTP transfer");
        return false;
    }
    if (uninstaller.running()) {
        announce("Wait for deletion to finish");
        return false;
    }
    // Установку прерывать нельзя, а загрузка сохранит состояние и продолжится после перезапуска.
    if (!updates.pauseForLaunch()) {
        updates.resumeAfterLaunchFailure();
        announce("Wait for update to finish");
        return false;
    }
    return true;
};

// Плагины. Проверку файлов ведет отдельный поток, окна показывает и закрывает основной.
struct PluginCheck {
    SDL_Thread *thread = nullptr;
    std::atomic<int> state{-1}; // PluginSetup::State, -1 пока неизвестно.
    std::atomic<bool> done{false};
    bool rival = false, updated = false, available = false;
    PluginSetup::Result result = PluginSetup::done;
    static int run(void *raw) {
        auto &self = *(PluginCheck *)raw;
        PluginSetup setup;
        self.available = setup.available();
        self.rival = setup.rivalActive();
        int state = setup.state();
        // Плагины уже стоят, а Horizon новее: меняем их без вопросов.
        if (self.available && state == PluginSetup::outdated) {
            self.result = setup.install();
            if (self.result == PluginSetup::done) {
                self.updated = true;
                state = PluginSetup::current;
            }
        }
        self.state.store(state);
        self.done.store(true);
        SDL_Event event{};
        event.type = SDL_USEREVENT;
        SDL_PushEvent(&event); // Будит основной цикл, если он спит.
        return 0;
    }
    void close() {
        if (thread)
            SDL_WaitThread(thread, nullptr);
        thread = nullptr;
    }
    ~PluginCheck() { close(); }
} pluginCheck;
auto confirmPluginDialog = [&]() {
    const PluginDialog dialog = pluginDialog;
    pluginDialog = PluginDialog::none;
    if (dialog == PluginDialog::restart) {
        if (!prepareExit())
            return;
        pluginRestart = exitRequested = true;
        announce("Restarting the console...");
        return;
    }
    const PluginSetup setup;
    const bool adding = dialog == PluginDialog::offer;
    const PluginSetup::Result result = adding ? setup.install() : setup.remove();
    startupMark(adding ? "plugins.install" : "plugins.remove", std::to_string((int)result).c_str());
    if (result != PluginSetup::done) {
        announce(pluginErrorText(result));
        return;
    }
    pluginCheck.state.store(adding ? PluginSetup::current : PluginSetup::absent);
    setPluginsDeclined(!adding);
    if (!adding && settings.startAtBoot) {
        settings.startAtBoot = 0;
        applyStartAtBoot();
        saveSettings(settingsPath, settings);
    }
    pluginDialog = PluginDialog::restart;
};
auto closePluginDialog = [&]() {
    if (pluginDialog == PluginDialog::offer)
        setPluginsDeclined(true);
    pluginDialog = PluginDialog::none;
};
auto changeSetting = [&](int direction) {
    int row = selectedSetting();
    if (row >= 0 && row < settingsCount) {
        ftp.sample();
        if (row == 8 && ftp.uploading) {
            announce("Wait for FTP transfer");
            return;
        }
        Settings updated = settings;
        int count = settingCounts[row];
        if (row == 5) {
            // Показываем задержки по возрастанию, сохраняя прежние индексы на диске.
            const int order[] = {0, 1, 5, 2, 3, 4};
            int index = 0;
            while (index < count - 1 && order[index] != updated.values[row])
                ++index;
            updated.values[row] = order[(index + direction + count) % count];
        } else {
            updated.values[row] = (updated.values[row] + direction + count) % count;
        }
        if (!saveSettings(settingsPath, updated)) {
            announce("Could not save settings");
            return;
        }
        settings = updated;
        bool prevLang = russianUi;
        russianUi = settings.values[11] == 1;
        if (prevLang != russianUi) {
            invalidateTextWidthCache();
            for (auto &a : apps)
                a.wrappedDescReady = false;
            for (auto &a : apps)
                setVpkFallbackDescription(a);
            // Не меняем порядок apps: атлас и загрузчик обложек хранят индексы приложений.
            applyPsvitaAliveCatalog(apps, psvitaAlivePath, false);
            customizeStore(apps);
            applyMetaCache(apps, metaCache, false);
            applyStoreUpdates(apps, storeReleases);
        }
        if (row == 1) {
            int item = visible.empty() ? -1 : visible[selected];
            refresh();
            auto it = std::find(visible.begin(), visible.end(), item);
            if (it != visible.end())
                selected = (int)(it - visible.begin());
            layoutReset = true;
        }
        if (row == 8) {
            ftpForSession = false;
            startupLog.mark("ftp.setting.change.begin", settings.values[8] ? "enabled" : "disabled");
            if (settings.values[8] && deviceStatus.network == 1)
                ftp.update(deviceStatus);
            else
                ftp.stop();
            startupLog.mark("ftp.setting.change.done");
        }
        lastInput = SDL_GetTicks();
    } else if ((row >= 15 && row <= 18) || row == 25 || row == 22 || row == 23 || row == 31 ||
               row == 32 || row == 33) {
#ifdef __vita__
        if (((row == 32 && !settings.gameClock) || (row == 33 && settings.gameRadio == gameRadioOn)) &&
            !homePlugin &&
            pluginCheck.state.load() != PluginSetup::current) {
            announce(tr("Install the Horizon plugins first"));
            return;
        }
#endif
        Settings updated = settings;
        if (row == 15)
            updated.hideSystemApps = (updated.hideSystemApps + direction + 2) % 2;
        else if (row == 25)
            updated.showHiddenApps = (updated.showHiddenApps + direction + 2) % 2;
        else if (row == 31)
            updated.showClocks = !updated.showClocks;
        else if (row == 32)
            updated.gameClock = (updated.gameClock + direction + gameClockModes) % gameClockModes;
        else if (row == 33)
            updated.gameRadio = (updated.gameRadio + direction + gameRadioModes) % gameRadioModes;
        else if (row == 16)
            updated.ftpIdleTimeout = (updated.ftpIdleTimeout + direction + 6) % 6;
        else if (row == 17)
            updated.fpsLimit = (updated.fpsLimit + direction + 2) % 2;
        else if (row == 18)
            updated.hideEmptyCategories = (updated.hideEmptyCategories + direction + 2) % 2;
        else {
            changeAutoUpdate(updated, row, direction);
        }
        if (!saveSettings(settingsPath, updated)) {
            announce("Could not save settings");
            return;
        }
        settings = updated;
        if (row == 15 || row == 18 || row == 25) {
            int oldItem = visible.empty() ? -1 : visible[selected];
            refresh();
            if (oldItem >= 0) {
                auto it = std::find(visible.begin(), visible.end(), oldItem);
                if (it != visible.end())
                    selected = (int)(it - visible.begin());
            }
            layoutReset = true;
        }
        if ((row == 22 || row == 23) && settings.autoDownloadUpdates && metaAsync &&
            deviceStatus.network == 1 && !metaSync.isBusy()) {
            nextMetaSyncAt = SDL_GetTicks() + 15u * 60u * 1000u;
            lastMetaSyncTime = (int64_t)time(nullptr);
            writeMetaCheckTime(metaCheckPath, lastMetaSyncTime);
            metaSync.request(metaCachePath, apps);
        }
        lastInput = SDL_GetTicks();
    } else if (row == 30) {
        if (pluginCheck.thread && !pluginCheck.done.load())
            return;
        if (pluginCheck.state.load() > PluginSetup::absent)
            pluginDialog = PluginDialog::remove;
        else if (pluginCheck.available) {
            pluginRival = PluginSetup().rivalActive();
            pluginDialog = PluginDialog::offer;
        } else
            announce("Plugins are missing in this build");
    } else if (row == 29) {
#ifdef __vita__
        // Без плагинов запускать Horizon некому.
        if (!settings.startAtBoot && !homePlugin && pluginCheck.state.load() != PluginSetup::current) {
            announce(tr("Install the Horizon plugins first"));
            return;
        }
#endif
        const Settings previous = settings;
        settings.startAtBoot = !settings.startAtBoot;
        if (!applyStartAtBoot() || !saveSettings(settingsPath, settings)) {
            settings = previous;
            applyStartAtBoot();
            announce("Could not save settings");
        }
        lastInput = SDL_GetTicks();
    } else if (row == 12) {
        if (coverAsync) {
            coverLoader.pauseAndWait();
            coverLoader.clear();
            coverLoader.resume();
        }
        coverAtlas.init(apps.size());
        // Список может не измениться, а обложки все равно нужно загрузить заново.
        iconChecked.assign(apps.size(), false);
        if (libAsync) {
            libLoader.request(library, effectiveCachePath, true);
            announce("Scanning applications...");
        } else {
            apps = scan(library, effectiveCachePath, true);
            applyPsvitaAliveCatalog(apps, psvitaAlivePath);
            applyMetaCache(apps, metaCache);
            applyStoreUpdates(apps, storeReleases);
            customizeStore(apps);
            cleanupCoverCache(apps);
            coverAtlas.init(apps.size());
            iconChecked.assign(apps.size(), false);
            cardScales.assign(apps.size(), .85f);
            diskPrewarmed.assign(apps.size(), false);
            recountPrewarm();
            cardPositions.clear();
            cardSides.clear();
            selected = 0;
            refresh(true);
            storageInfo = readStorageInfo();
            announce("Library refreshed");
        }
    } else if (row == 26) {
        openAppList();
    } else if (row == 27) {
        openTransfer();
    } else if (row == 19) {
#ifdef __vita__
        announce("Cover cache cleanup is available on Mac");
#else
        if (coverAsync) {
            coverLoader.pauseAndWait();
            coverLoader.clear();
            coverLoader.resume();
        }
        int removed = clearLocalCoverCache();
        coverAtlas.clear();
        coverAtlas.init(apps.size());
        iconChecked.assign(apps.size(), false);
        std::fill(diskPrewarmed.begin(), diskPrewarmed.end(), false);
        recountPrewarm();
        layoutReset = true;
        announce(std::string("Cover cache cleared: ") + std::to_string(removed));
#endif
    } else if (row == 20) {
        fullResetConfirm = true;
    } else if (row == 21) {
        installSelfUpdate();
        lastInput = SDL_GetTicks();
    } else if (row == 13 || row == 28) {
        if (!prepareExit())
            return;
        if (row == 28) {
            // Обычное завершение: сообщение на экран, затем остановка потоков, сети и графики.
            // Загрузки продолжит плагин, метки возврата нет, поэтому LiveArea останется открытой.
            handOverDownloads();
            exitRequested = true;
            announce("Closing Horizon...");
            return;
        }
        // Новый процесс запускаем только после полного закрытия графики, сети и потоков,
        // иначе система не может завершить прежний и зависает.
        restartRequested = true;
        announce("Restarting Horizon...");
    } else if (row == 14)
        aboutOpen = true;
};
