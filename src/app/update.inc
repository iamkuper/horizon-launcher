// Обработка событий и обновление состояния за кадр.
const auto perfUpdateStart = perfTrace.stamp();
Uint32 loopStart = SDL_GetTicks();
bool redraw = firstRender || shot || testControls || testCategory || testLaunch || testSettings ||
              testLanguage;
// Не конкурируем с первым кадром за CPU и ввод-вывод при декодировании обложек.
if (firstUiPresentLogged && !startupCoversQueued) {
    startupCoversQueued = true;
    queueVisibleCovers();
}
#ifdef __vita__
// Плагины проверяем после первого кадра, чтобы не задерживать запуск.
if (firstUiPresentLogged && !pluginCheck.thread && !pluginCheck.done.load())
    pluginCheck.thread = SDL_CreateThread(PluginCheck::run, "plugins", &pluginCheck);
if (pluginCheck.thread && pluginCheck.done.load()) {
    // Окно ждет, пока библиотека открыта и поверх нее ничего нет.
    const bool ask = pluginCheck.available && pluginCheck.state.load() == PluginSetup::absent && !pluginsDeclined();
    if (pluginCheck.result != PluginSetup::done)
        announce(pluginErrorText(pluginCheck.result));
    if (!(ask || pluginCheck.updated))
        pluginCheck.close();
    else if (!settingsOpen && !storeOpen && !downloadsOpen && !configureOpen && !renameOpen && !categoryPicker &&
             !uninstallConfirm && cancelConfirmId.empty() && !exitRequested && !restartRequested) {
        pluginRival = pluginCheck.rival;
        pluginDialog = ask ? PluginDialog::offer : PluginDialog::restart;
        pluginCheck.close();
        redraw = true;
    }
}
#endif
if (firstUiPresentLogged && psvitaAliveCheckRequested && !psvitaAliveSyncRunning) {
    psvitaAliveCheckRequested = false;
    if (psvitaAliveNeedsRefresh(apps, psvitaAlivePath)) {
        psvitaAlivePrep.start(apps, psvitaAlivePath);
        psvitaAliveSyncRunning = true;
    }
}
if (psvitaAliveSyncRunning && psvitaAlivePrep.done.load()) {
    psvitaAlivePrep.finish();
    psvitaAliveSyncRunning = false;
    std::string selectedId = !visible.empty() ? apps[visible[selected]].id : "";
    // Сохраняем индексы приложений для атласа обложек.
    applyPsvitaAliveCatalog(apps, psvitaAlivePath, false);
    applyMetaCache(apps, metaCache, false);
    applyStoreUpdates(apps, storeReleases);
    refresh(false);
    for (size_t i = 0; i < visible.size(); ++i)
        if (apps[visible[i]].id == selectedId) {
            selected = (int)i;
            break;
        }
    layoutReset = true;
    redraw = true;
}
// Освобождаем текстуры карточек при выходе из магазина. Файловый кеш остается на диске для следующего открытия.
if (!storeOpen && !storeResidentCards.empty()) {
    for (size_t i : storeResidentCards) {
        if (i < storeCardTextures.size() && storeCardTextures[i]) {
            SDL_DestroyTexture(storeCardTextures[i]);
            storeCardTextures[i] = nullptr;
            storeCardRequested[i] = false;
        }
        if (i < storeTitleIcons.size() && storeTitleIcons[i]) {
            SDL_DestroyTexture(storeTitleIcons[i]);
            storeTitleIcons[i] = nullptr;
            storeTitleIconRequested[i] = false;
        }
    }
    storeResidentCards.clear();
}
if (firstUiPresentLogged && !storePrepStarted) {
    storePrepStarted = true;
    startupStorePrep.start(storeCatalogPath);
}
bool networkChecksReady = networkChecksNotBefore != 0 &&
                          SDL_TICKS_PASSED(SDL_GetTicks(), networkChecksNotBefore);
if (networkChecksReady && storePrepConsumed && deviceStatus.network == 1 && !updates.busy() && !ftp.uploading && !webTransfer.receiving) {
    int64_t wallNow = (int64_t)time(nullptr);
    if (wallNow > 0 && lastStoreCheckTime > wallNow) {
        // При переводе системных часов начинаем новый часовой интервал.
        lastStoreCheckTime = wallNow;
        writeMetaCheckTime(storeCheckPath, wallNow);
    }
    if (wallNow > 0 && (lastStoreCheckTime <= 0 || wallNow - lastStoreCheckTime >= 3600) &&
        storeCatalogSync.start(storeCatalogPath)) {
        lastStoreCheckTime = wallNow;
        writeMetaCheckTime(storeCheckPath, wallNow);
    }
}
// Новую версию Horizon проверяем не чаще раза в 6 часов, после ошибки — через 15 минут.
if (networkChecksReady && deviceStatus.network == 1 && !updates.busy() && !ftp.uploading && !webTransfer.receiving &&
    !selfUpdateCheck.thread && (!nextSelfCheckAt || SDL_TICKS_PASSED(SDL_GetTicks(), nextSelfCheckAt))) {
    nextSelfCheckAt = SDL_GetTicks() + 15u * 60u * 1000u;
    int64_t age = (int64_t)time(nullptr) - selfRelease.checkedAt;
    if (age < 0 || age >= selfCheckInterval)
        selfUpdateCheck.start();
}
{
    const std::string knownVersion = selfRelease.version;
    const bool selfCheckEnded = selfUpdateCheck.thread && selfUpdateCheck.done.load();
    const bool selfCheckOk = selfUpdateCheck.take(selfRelease);
    if (selfCheckOk) {
        selfRelease.checkedAt = (int64_t)time(nullptr);
        writeSelfRelease(selfReleasePath, selfRelease);
        updaterCurrent = UpdaterSetup::current(selfRelease);
        selfPackageReady =
            selfUpdateAvailable(selfRelease) &&
            UpdateService::fileSize(UpdateService::selfPackagePath(selfRelease.version)) > 0;
        // Сообщаем о каждом выпуске один раз, дальше он виден в настройках.
        if (selfUpdateAvailable(selfRelease) &&
            (selfCheckManual || selfRelease.version != knownVersion))
            announce((russianUi ? "Доступен Horizon " : "Horizon available: ") + selfRelease.version);
        redraw = true;
    }
    if (selfCheckEnded && selfCheckManual) {
        selfCheckManual = false;
        if (!selfCheckOk)
            announce("Could not check for updates");
        else if (!selfUpdateAvailable(selfRelease))
            announce("The latest version is already installed");
        redraw = true;
    }
}
// Updater новой версии ставим в фоне без уведомлений, чтобы обновление началось сразу по кнопке.
if (networkChecksReady && deviceStatus.network == 1 && !updates.busy() && !ftp.uploading && !webTransfer.receiving &&
    !uninstaller.running() && !updaterSetup.running() && !updaterCurrent &&
    selfUpdateAvailable(selfRelease) &&
    (!nextUpdaterSetupAt || SDL_TICKS_PASSED(SDL_GetTicks(), nextUpdaterSetupAt))) {
    nextUpdaterSetupAt = SDL_GetTicks() + 15u * 60u * 1000u;
    updaterSetup.start(selfRelease);
}
{
    bool ready = false;
    if (updaterSetup.take(ready)) {
        updaterInstalled = UpdaterSetup::installed();
        updaterCurrent = UpdaterSetup::current(selfRelease);
        redraw = true;
        if (updaterLaunchPending) {
            // Прежний Updater тоже умеет обновить Horizon.
            if (ready || updaterInstalled)
                launchUpdater();
            else {
                updaterLaunchPending = false;
                announce("Could not install Horizon Updater");
            }
        }
    }
}
std::vector<StoreRelease> refreshedStore;
bool localStoreReady = storePrepStarted && !storePrepConsumed && startupStorePrep.done.load();
if (localStoreReady) {
    refreshedStore = startupStorePrep.take();
    storePrepConsumed = true;
}
// Принимаем новый каталог только в основном потоке. Перестраиваем фильтры и восстанавливаем открытую карточку по ID, если она еще существует.
if (localStoreReady || storeCatalogSync.take(refreshedStore)) {
    std::string detailId = storeDetail >= 0 ? storeReleases[storeDetail].id : "";
    int previousDetailScroll = storeDetailScroll, previousGalleryScroll = storeGalleryScroll;
    closeStoreDetail();
    std::string keepCategory =
        storeCategories.empty() ? "all" : storeCategories[storeCategorySelected];
    for (SDL_Texture *texture : storeCardTextures)
        if (texture)
            SDL_DestroyTexture(texture);
    for (SDL_Texture *texture : storeTitleIcons)
        if (texture)
            SDL_DestroyTexture(texture);
    storeResidentCards.clear();
    storeReleases = std::move(refreshedStore);
    if (localStoreReady) {
        startupLog.mark("store.catalog.loaded");
        for (App &app : apps) {
            if (!app.isVpk || app.packageTitleId.empty())
                continue;
            auto release = std::find_if(storeReleases.begin(), storeReleases.end(),
                                       [&](const StoreRelease &r) { return r.id == app.packageTitleId; });
            if (release != storeReleases.end() && !release->description.empty()) {
                app.description = release->description;
                app.localDescription = true;
                app.wrappedDescReady = false;
            }
        }
    }
    applyStoreUpdates(apps, storeReleases);
    queueAvailableUpdates();
    storeShortMarkdown.clear();
    storeTitleCache.clear();
    storeCardTextures.assign(storeReleases.size(), nullptr);
    storeTitleIcons.assign(storeReleases.size(), nullptr);
    storeCardRequested.assign(storeReleases.size(), false);
    storeTitleIconRequested.assign(storeReleases.size(), false);
    rebuildStoreCategories(keepCategory);
    rebuildStoreFilter();
    ensureStoreCategoryVisible();
    if (!detailId.empty()) {
        for (size_t i = 0; i < storeReleases.size(); ++i)
            if (storeReleases[i].id == detailId) {
                showStoreDetail((int)i);
                storeDetailScroll = previousDetailScroll;
                storeGalleryScroll =
                    std::min(previousGalleryScroll,
                             std::max(0, (int)storeGalleryPaths.size() * galleryStep - 12 - 860));
                break;
            }
    }
    startupLog.mark("store.catalog.ui.refreshed");
    redraw = true;
}
std::vector<StoreIconLoader::Ready> readyStoreCards;
const bool storeImagesReady = storeIconLoader.takeReady(readyStoreCards);
if (!downloadsOpen && !appListOpen && !taskIcons.empty())
    clearTaskIcons();
for (const auto &ready : readyStoreCards)
    for (auto &entry : taskIcons)
        if (!entry.second.texture && entry.second.path == ready.path) {
            entry.second.texture = storeTextureFromRgba(ready.rgba, ready.w, ready.h);
            redraw = true;
        }
// Заменяем маленькую иконку карточки загрузки на чёткую.
for (auto &ready : readyStoreCards) {
    if (ready.w != cardSize || ready.h != cardSize)
        continue;
    for (const auto &entry : storePendingCards) {
        if (entry.second.packageTitleId != ready.id || !storeCoversReady.insert(entry.first).second)
            continue;
        SDL_Surface *surface = storeIconSurface(ready.rgba, cardSize, ready.id);
        if (!surface)
            continue;
        saveRawCoverSurface(artPath(entry.second, "covers"), surface);
        for (size_t i = 0; i < apps.size(); ++i)
            if (apps[i].id == entry.first) {
                // Картинка пользователя важнее иконки магазина.
                if (!customCoverPath(apps[i]).empty())
                    break;
                coverAtlas.drop((int)i);
                iconChecked[i] = coverAtlas.insert((int)i, surface, visible, 0, (int)visible.size());
                break;
            }
        SDL_FreeSurface(surface);
        auto icon = taskIcons.find(entry.first);
        if (icon != taskIcons.end()) {
            if (icon->second.texture)
                SDL_DestroyTexture(icon->second.texture);
            taskIcons.erase(icon);
        }
        redraw = true;
    }
}
// Запрос повторяем: магазин очищает очередь изображений, а сеть может появиться позже.
if (storeCoversReady.size() < storePendingCards.size() &&
    SDL_TICKS_PASSED(SDL_GetTicks(), storeCoversCheckAt)) {
    storeCoversCheckAt = SDL_GetTicks() + 500;
    for (const auto &entry : storePendingCards) {
        if (storeCoversReady.count(entry.first))
            continue;
        auto release = std::find_if(
            storeReleases.begin(), storeReleases.end(),
            [&](const StoreRelease &r) { return r.id == entry.second.packageTitleId; });
        if (release != storeReleases.end() && !release->icon.empty())
            storeIconLoader.request(release->icon, storeCoverCachePath(storeAssetDir, *release),
                                    release->id, cardSize, cardSize, 0);
    }
}
if (storeImagesReady && storeOpen) {
    for (auto &ready : readyStoreCards) {
        if (ready.w == galleryW && ready.h == galleryH) {
            if (storeDetail >= 0 &&
                std::find(storeGalleryPaths.begin(), storeGalleryPaths.end(), ready.path) !=
                    storeGalleryPaths.end() &&
                !storeGalleryTextures.count(ready.path)) {
                auto *texture = storeTextureFromRgba(ready.rgba, ready.w, ready.h);
                if (texture)
                    storeGalleryTextures[ready.path] = texture;
            }
            continue;
        }
        for (size_t i = 0; i < storeReleases.size(); i++) {
            if (storeReleases[i].id != ready.id)
                continue;
            SDL_Texture **target = nullptr;
            if (ready.w == storeTitleIconSize && ready.h == storeTitleIconSize) {
                if (storeIconCachePath(storeAssetDir, storeReleases[i]) != ready.path)
                    continue;
                target = &storeTitleIcons[i];
            } else {
                std::string url = storeCardImageUrl(storeReleases[i]);
                if (storeImageCachePath(storeAssetDir, storeReleases[i], url) != ready.path)
                    continue;
                target = &storeCardTextures[i];
            }
            if (!*target) {
                *target = storeTextureFromRgba(ready.rgba, ready.w, ready.h);
                if (*target)
                    storeResidentCards.insert(i);
            }
            break;
        }
    }
    redraw = true;
}
// «Экран и интерфейс» — второй раздел, язык — первая строка.
if (testLanguage && frame >= 1 && frame <= 6) {
    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    const SDL_Keycode keys[] = {SDLK_s,     SDLK_DOWN,   SDLK_RETURN,
                                SDLK_RIGHT, SDLK_ESCAPE, SDLK_ESCAPE};
    key.key.keysym.sym = keys[frame - 1];
    SDL_PushEvent(&key);
}
// Открываем первый раздел настроек, меняем первую строку и выходим.
if (testSettings && frame >= 1 && frame <= 5) {
    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    key.key.keysym.sym = frame == 1   ? SDLK_s
                         : frame == 2 ? SDLK_RETURN
                         : frame == 3 ? SDLK_RIGHT
                                      : SDLK_ESCAPE;
    SDL_PushEvent(&key);
}
if (testLaunch && frame == 1) {
    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    key.key.keysym.sym = SDLK_RETURN;
    SDL_PushEvent(&key);
}
if (testWake && !wakeInjected && frame >= 1) {
    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    key.key.keysym.sym = SDLK_UNKNOWN;
    SDL_PushEvent(&key);
    wakeInjected = true;
}
// Категория меняется через меню «Настроить».
if (testCategory && frame >= 1 && frame <= 5) {
    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    key.key.keysym.sym = frame == 1 ? SDLK_c : (frame == 3 || frame == 4 ? SDLK_RIGHT : SDLK_RETURN);
    SDL_PushEvent(&key);
}
// Из настроек и чужой категории одна клавиша возвращает на главную страницу.
if (testControls && ((frame >= 7 && frame <= 9) || frame == 11)) {
    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    key.key.keysym.sym = frame == 7   ? SDLK_e
                         : frame == 8 ? SDLK_s
                         : frame == 9 ? SDLK_RETURN
                                      : SDLK_HOME;
    SDL_PushEvent(&key);
}
if (testControls && frame >= 1 && frame <= 3) {
    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    key.key.keysym.sym = frame == 1 ? SDLK_RIGHT : SDLK_e;
    SDL_PushEvent(&key);
}

#ifdef __vita__
// Короткое нажатие PS ловит плагин. Без него PS открывает LiveArea.
// Опрос также сообщает плагину, что Horizon отвечает: иначе тот вернет кнопку системе.
if (homePlugin && horizonHomePoll() == 1) {
    startupLog.mark("ps.home");
    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    key.key.keysym.sym = SDLK_HOME;
    SDL_PushEvent(&key);
}
#endif
// Разбираем все накопленные события SDL. Первое нажатие после затемнения одновременно будит экран и передается обычным обработчикам.
SDL_Event e;
while (!quit && SDL_PollEvent(&e))
    handleInputEvent(e, redraw);
if (quit)
    break;
#ifdef __vita__
// Обрабатываем аппаратные события только в главном потоке.
unsigned powerEvents = powerLifecycle.events.exchange(0);
if (powerEvents) {
    char detail[32];
    std::snprintf(detail, sizeof detail, "flags=%08X", powerEvents);
    // Пока система засыпает, на карту не пишем.
    if (powerEvents & (SCE_POWER_CB_SYSTEM_SUSPEND | SCE_POWER_CB_APP_SUSPEND))
        startupLog.hold();
    startupLog.mark("power.hardware.event", detail);
    if (powerEvents & (SCE_POWER_CB_SYSTEM_SUSPEND | SCE_POWER_CB_APP_SUSPEND)) {
        powerSuspended = true;
        powerSuspendedAt = SDL_GetTicks();
        clocks.restore();
        pauseDownloadsForSystemUi();
        // Закрываем сокеты до приостановки приложения, если уведомление
        // успело поступить в главный поток до системного сна.
        // Потоки завершаются сами: ждать их здесь нельзя, сеть уже может спать.
        ftp.stop();
        webTransfer.stopping = true;
        localName.stopping = true;
    }
    if (powerEvents & (SCE_POWER_CB_SYSTEM_RESUME | SCE_POWER_CB_APP_RESUME)) {
        leavePowerSuspend("resume");
        systemTimers.readSleep();
        clocks.restore();
        if (!storeKeyboardOpen && !renameOpen)
            resumeDownloadsFromSystemUi();
        ftpRestartPending = true;
        lastInput = SDL_GetTicks();
        idleDisplayOff = false;
        redraw = true;
    }
}
// Vita SDL2 не всегда передает событие возврата в foreground.
// Системный Resume дает дополнительный сигнал для восстановления интерфейса и FTP.
static Uint32 nextSystemEventCheck = 0;
Uint32 systemEventNow = SDL_GetTicks();
if (SDL_TICKS_PASSED(systemEventNow, nextSystemEventCheck)) {
    nextSystemEventCheck = systemEventNow + 250u;
    SceAppMgrSystemEvent systemEvent{};
    if (sceAppMgrReceiveSystemEvent(&systemEvent) >= 0 &&
        systemEvent.systemEvent == SCE_APPMGR_SYSTEMEVENT_ON_RESUME) {
        leavePowerSuspend("system_event");
        startupLog.mark("power.app.resume.system_event");
        clocks.restore();
        if (!storeKeyboardOpen && !renameOpen)
            resumeDownloadsFromSystemUi();
        ftpRestartPending = true;
        idleDisplayOff = false;
        lastInput = systemEventNow;
        redraw = true;
    }
}
if (renameOpen) {
    bool visibleIme = SDL_IsScreenKeyboardShown(window) == SDL_TRUE;
    renameImeSeen = renameImeSeen || visibleIme;
    if (!visibleIme && (renameImeSeen || SDL_GetTicks() - renameStarted > 5000u)) {
        closeRename(!renameReplace);
        redraw = true;
    }
}
// Обрабатываем состояние системной клавиатуры поиска и принимаем результат после закрытия диалога.
if (storeOpen && storeKeyboardOpen) {
    Uint32 nowKeyboard = SDL_GetTicks();
    bool imeVisible = SDL_IsScreenKeyboardShown(window) == SDL_TRUE;
    if (imeVisible)
        storeKeyboardSeen = true;
    if (imeVisible != lastImeVisible) {
        char state[40];
        std::snprintf(state, sizeof(state), "shown=%d", imeVisible ? 1 : 0);
        startupLog.mark("store.search.ime_state", state);
        lastImeVisible = imeVisible;
    }
    if (nowKeyboard - lastImeHeartbeat >= 1000) {
        char state[96];
        std::snprintf(state, sizeof(state), "shown=%d seen=%d focused=%d text_len=%u",
                      imeVisible ? 1 : 0, storeKeyboardSeen ? 1 : 0, storeSearchFocused ? 1 : 0,
                      (unsigned)storeSearch.size());
        startupLog.mark("store.search.heartbeat", state);
        lastImeHeartbeat = nowKeyboard;
    }
    if ((storeKeyboardSeen && !imeVisible) ||
        (nowKeyboard - storeKeyboardStart > 5000 && !imeVisible)) {
        storeKeyboardOpen = false;
        storeSearchFocused = false;
        storeSearchReplaceOnInput = false;
        redraw = true;
        startupLog.mark("store.search.keyboard.closed");
    }
}
if (powerSuspended) {
    // Нажатие любой кнопки означает, что приставка не спит. Не все кнопки приходят событием SDL.
    // Младшие 16 бит - игровые кнопки; питание, громкость и наушники не учитываем.
    SceCtrlData buttons{};
    if (sceCtrlPeekBufferPositiveExt(0, &buttons, 1) > 0 && (buttons.buttons & 0xFFFFu)) {
        leavePowerSuspend("button");
        lastInput = SDL_GetTicks();
        idleDisplayOff = false;
    } else if ((Uint32)(SDL_GetTicks() - powerSuspendedAt) >= 8000u)
        // Система предупредила о сне, но не уснула: так бывает, когда сон запрещен на зарядке.
        leavePowerSuspend("timeout");
    else {
        SDL_Delay(50);
        continue;
    }
    redraw = true;
}
#endif

if (libAsync) {
    std::vector<App> scannedApps;
    if (libLoader.take(scannedApps)) {
        psvitaAliveCheckRequested = true;
        applyPsvitaAliveCatalog(scannedApps, psvitaAlivePath);
        applyMetaCache(scannedApps, metaCache);
        applyStoreUpdates(scannedApps, storeReleases);
        for (const auto &entry : storePendingCards)
            if (std::none_of(scannedApps.begin(), scannedApps.end(),
                             [&](const App &a) { return a.id == entry.first; }))
                scannedApps.push_back(entry.second);
        bool pendingInstallFound =
            !pendingInstalledTitleId.empty() &&
            std::any_of(scannedApps.begin(), scannedApps.end(), [&](const App &app) {
                return !app.isVpk && app.id == pendingInstalledTitleId;
            });
        bool activityChanged =
            reconcileActivity(launchHistory, scannedApps, apps,
                              pendingInstalledTitleId.empty() || pendingInstallFound);
        if (activityChanged)
            saveHistory(historyPath, launchHistory);
        bool listChanged = scannedApps.size() != apps.size();
        if (!listChanged) {
            for (size_t i = 0; i < apps.size(); ++i) {
                if (apps[i].id != scannedApps[i].id || apps[i].title != scannedApps[i].title ||
                    apps[i].description != scannedApps[i].description ||
                    apps[i].dirMtime != scannedApps[i].dirMtime) {
                    listChanged = true;
                    break;
                }
            }
        }
        if (listChanged || pendingInstallFound || activityChanged) {
            std::string prevId =
                (!visible.empty() && selected >= 0 && selected < (int)visible.size())
                    ? apps[visible[selected]].id
                    : "";
            std::string installedFocusId;
            if (!pendingInstalledTitleId.empty()) {
                auto installed =
                    std::find_if(scannedApps.begin(), scannedApps.end(), [&](const App &app) {
                        return !app.isVpk && app.id == pendingInstalledTitleId;
                    });
                if (installed != scannedApps.end()) {
                    installedFocusId = installed->id;
                    category = effectiveCategory(*installed);
                    pendingInstalledTitleId.clear();
                }
            }
            if (coverAsync) {
                coverLoader.pauseAndWait();
                coverLoader.clear();
                coverLoader.resume();
            }
            apps = std::move(scannedApps);
            coverAtlas.init(apps.size());
            iconChecked.assign(apps.size(), false);
            cardScales.assign(apps.size(), .85f);
            diskPrewarmed.assign(apps.size(), false);
            recountPrewarm();
            cardPositions.clear();
            cardSides.clear();
            refresh(true, false, false);
            if (!installedFocusId.empty() && metaAsync)
                metaSync.request(metaCachePath, apps);
            if (!installedFocusId.empty()) {
                for (size_t j = 0; j < visible.size(); ++j)
                    if (apps[visible[j]].id == installedFocusId) {
                        selected = (int)j;
                        scroll = scrollTarget(visible, apps, category, selected);
                        layoutReset = true;
                        break;
                    }
            } else if (!prevId.empty()) {
                for (size_t j = 0; j < visible.size(); ++j) {
                    if (apps[visible[j]].id == prevId) {
                        selected = (int)j;
                        scroll = scrollTarget(visible, apps, category, selected);
                        layoutReset = true;
                        break;
                    }
                }
            }
            if (firstUiPresentLogged)
                queueVisibleCovers();
            storageInfo = readStorageInfo();
            if (appListOpen)
                buildAppList();
            redraw = true;
        }
        pendingCacheCleanup = true;
    }
}

if (metaAsync) {
    std::unordered_map<std::string, MetaCacheEntry> updatedMeta;
    if (metaSync.take(updatedMeta)) {
        metaCache = std::move(updatedMeta);
        std::string prevId = (!visible.empty() && selected >= 0 && selected < (int)visible.size())
                                 ? apps[visible[selected]].id
                                 : "";
        // Не меняем порядок apps: атлас и загрузчик обложек хранят индексы приложений.
        applyPsvitaAliveCatalog(apps, psvitaAlivePath, false);
        applyMetaCache(apps, metaCache, false);
        applyStoreUpdates(apps, storeReleases);
        refresh(false);
        if (!prevId.empty()) {
            for (size_t j = 0; j < visible.size(); ++j) {
                if (apps[visible[j]].id == prevId) {
                    selected = (int)j;
                    break;
                }
            }
        }
        if (!pendingUpdateId.empty()) {
            auto pending = std::find_if(apps.begin(), apps.end(),
                                        [&](const App &app) { return app.id == pendingUpdateId; });
            if (pending != apps.end()) {
                char detail[224];
                std::snprintf(detail, sizeof(detail),
                              "app=%s titleid=%s installed=%s latest=%s url_len=%u has_update=%d",
                              pending->id.c_str(), metadataId(*pending).c_str(),
                              pending->version.c_str(), pending->latestVersion.c_str(),
                              (unsigned)pending->latestVpkUrl.size(),
                              hasAvailableUpdate(*pending) ? 1 : 0);
                startupMark("update.link.applied", detail);
            }
            if (pending != apps.end() && hasAvailableUpdate(*pending) &&
                !pending->latestVpkUrl.empty()) {
                if (updates.enqueue(*pending)) {
                    char detail[128];
                    std::snprintf(detail, sizeof(detail), "id=%s version=%s url_len=%u",
                                  pending->id.c_str(), pending->latestVersion.c_str(),
                                  (unsigned)pending->latestVpkUrl.size());
                    startupMark("update.queue.added", detail);
                    pendingUpdateId.clear();
                    notice.clear();
                    noticeUntil = 0;
                }
            } else if (!metaSync.isBusy()) {
                startupMark("update.queue.link_missing",
                            pending == apps.end() ? "selected app missing after scan"
                                                  : "metadata result has no usable download URL");
                pendingUpdateId.clear();
                notice.clear();
                noticeUntil = 0;
            }
        }
        queueAvailableUpdates();
        redraw = true;
    }
}

if (pendingCacheCleanup && !(libAsync && libLoader.isBusy()) &&
    !(coverAsync && coverLoader.isBusy())) {
    pendingCacheCleanup = false;
    cleanupCoverCache(apps);
}

Uint32 repeatNow = SDL_GetTicks();
// Левый стик использует отдельный повтор, чтобы не мешать крестовине.
// Порог отпускания ниже порога отклонения и устраняет дрожание около центра.
int stickX = 0, stickY = 0;
#ifdef __vita__
SceCtrlData stickState{};
if (sceCtrlPeekBufferPositiveExt(0, &stickState, 1) > 0) {
    // Не все аппаратные кнопки имеют соответствующее событие SDL.
    if (idleDisplayOff && stickState.buttons) {
        idleDisplayOff = false;
        lastInput = repeatNow;
        redraw = true;
    }
    stickX = ((int)stickState.lx - 128) * 256;
    stickY = ((int)stickState.ly - 128) * 256;
}
#else
if (pad) {
    stickX = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
    stickY = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
}
#endif
int context = appListActive() ? 3 : downloadsOpen || settingsOpen || categoryPicker || configureOpen || uninstallConfirm || pluginDialog != PluginDialog::none || !cancelConfirmId.empty() || renameOpen || (storeOpen && (storeKeyboardOpen || storeDetail >= 0))
                  ? 0
                  : (storeOpen ? 2 : 1);
int direction = 0;
if (context) {
    int threshold = stickDirection && context == stickContext ? 12000 : 18000;
    if (context != 3 && std::abs(stickX) >= threshold &&
        (context == 1 || std::abs(stickX) >= std::abs(stickY)))
        direction = stickX < 0 ? 1 : 2;
    else if (context >= 2 && std::abs(stickY) >= threshold)
        direction = stickY < 0 ? 3 : 4;
}
if (direction != stickDirection || context != stickContext) {
    stickDirection = direction;
    stickContext = context;
    stickRepeat.direction = 0;
    if (direction) {
        stickRepeat.press(direction, repeatNow);
        if (context == 2)
            moveStoreSelection(direction == 1 ? -1 : direction == 2 ? 1 : 0,
                               direction == 3 ? -1 : direction == 4 ? 1 : 0);
        else if (context == 3)
            moveAppList(direction == 3 ? -1 : 1);
        else if (!visible.empty())
            selected = std::max(0, std::min((int)visible.size() - 1,
                                           selected + (direction == 1 ? -1 : 1)));
        lastInput = repeatNow;
        if (idleDisplayOff) {
#ifdef __vita__
    #endif
            idleDisplayOff = false;
        }
        redraw = true;
    }
}
if (stickDirection) {
    lastInput = repeatNow;
    if (stickRepeat.poll(repeatNow)) {
        // Полное отклонение ускоряет прокрутку длинных списков.
        stickRepeat.next = repeatNow + (std::max(std::abs(stickX), std::abs(stickY)) > 26000 ? 70 : 120);
        if (context == 2)
            moveStoreSelection(direction == 1 ? -1 : direction == 2 ? 1 : 0,
                               direction == 3 ? -1 : direction == 4 ? 1 : 0);
        else if (context == 3)
            moveAppList(direction == 3 ? -1 : 1);
        else if (!visible.empty())
            selected = std::max(0, std::min((int)visible.size() - 1,
                                           selected + (direction == 1 ? -1 : 1)));
        redraw = true;
    }
}
if (storeOpen) {
    if (!storeKeyboardOpen && storeCategoryRepeat &&
        SDL_TICKS_PASSED(repeatNow, nextStoreCategoryRepeat)) {
        changeStoreCategory(storeCategoryRepeat);
        nextStoreCategoryRepeat = repeatNow + 120;
        redraw = true;
    }
    if (!storeKeyboardOpen && storeNavRepeat && SDL_TICKS_PASSED(repeatNow, nextStoreNavRepeat)) {
        if (storeNavRepeat == 1)
            moveStoreSelection(-1, 0);
        else if (storeNavRepeat == 2)
            moveStoreSelection(1, 0);
        else if (storeNavRepeat == 3)
            moveStoreSelection(0, -1);
        else if (storeNavRepeat == 4)
            moveStoreSelection(0, 1);
        nextStoreNavRepeat = repeatNow + 120;
        redraw = true;
    }
} else {
    int movement = padRepeat.poll(repeatNow) + keyRepeat.poll(repeatNow);
    if (movement && !visible.empty())
        selected = std::max(0, std::min((int)visible.size() - 1, selected + movement));
}
if (appListActive()) {
    if (const int movement = appListRepeat.poll(repeatNow)) {
        moveAppList(movement);
        lastInput = repeatNow;
        redraw = true;
    }
} else
    appListRepeat.direction = 0;
if (appListOpen)
    updateAppList();
// Отмена убирает карточки, поэтому забираем ее до определения выбранной карточки и расчета позиций:
// по ним рисуется этот же кадр.
bool deletionFinished = false;
{
    std::string removedId;
    bool removed = false;
    if (uninstaller.take(removedId, removed)) {
        if (removed) {
            updates.forget(removedId);
            storeVersions.forget(removedId);
            // Иначе заново установленная игра не появилась бы в библиотеке.
            setHidden(removedId, false);
            appList.erase(std::remove_if(appList.begin(), appList.end(),
                                         [&](const AppListRow &row) { return row.id == removedId; }),
                          appList.end());
            clampAppList(true);
            storageInfo = readStorageInfo();
            if (libAsync)
                libLoader.request(library, effectiveCachePath, true);
        }
        deletionFinished = true;
        announce(removed ? "Application deleted" : "Could not delete application");
        redraw = true;
    }
}
std::vector<UpdateJob> cancelledJobs;
if (updates.takeCancelled(cancelledJobs)) {
    for (const auto &job : cancelledJobs)
        if (job.storeInstall)
            removeStoreCard(job.id);
    storageInfo = readStorageInfo();
    if (!deletionFinished)
        announce("Download cancelled");
    redraw = true;
}
if (selected < 0)
    selected = 0;
int current = visible.empty() ? -1 : visible[selected];
if (current != old) {
    redraw = true;
    old = current;
}

SDL_Color targetBg = current >= 0 ? color(apps[current].accent) : SDL_Color{24, 38, 52, 255};
if (!settings.values[2]) {
    if (bgCurR != targetBg.r || bgCurG != targetBg.g || bgCurB != targetBg.b) {
        bgCurR = targetBg.r;
        bgCurG = targetBg.g;
        bgCurB = targetBg.b;
        redraw = true;
    }
} else {
    float dr = targetBg.r - bgCurR;
    float dg = targetBg.g - bgCurG;
    float db = targetBg.b - bgCurB;
    if (std::fabs(dr) > 0.25f || std::fabs(dg) > 0.25f || std::fabs(db) > 0.25f) {
        bgCurR += dr * 0.28f;
        bgCurG += dg * 0.28f;
        bgCurB += db * 0.28f;
        redraw = true;
    } else if (bgCurR != targetBg.r || bgCurG != targetBg.g || bgCurB != targetBg.b) {
        bgCurR = targetBg.r;
        bgCurG = targetBg.g;
        bgCurB = targetBg.b;
        redraw = true;
    }
}
bool bgAnimating =
    settings.values[2] && (bgCurR != targetBg.r || bgCurG != targetBg.g || bgCurB != targetBg.b);

if (cardLayout.update(visible, selected, settings.values[2] != 0, cardScales,
                      cardPositions, cardSides))
    redraw = true;
bool pinned = !visible.empty() && pinnedStoreId(apps[visible[0]], category);
int anchor = std::max(0, selected - (pinned ? 0 : 1));
float targetScroll = cardPositions.empty()
                         ? 0.f
                         : (float)cardPositions[std::min(anchor, (int)cardPositions.size() - 1)];
if (layoutReset) {
    scroll = targetScroll;
    layoutReset = false;
}
float distance = targetScroll - scroll;
if (!settings.values[2] && distance != 0.f) {
    scroll = targetScroll;
    redraw = true;
} else if (std::fabs(distance) > 0.5f) {
    scroll += distance * .39f;
    redraw = true;
} else if (distance != 0.f) {
    scroll = targetScroll;
    redraw = true;
}

int firstVis = std::max(0, (int)(std::lower_bound(cardPositions.begin(), cardPositions.end(),
                                                  (int)scroll - cardX - cardSize * 2 - 8) -
                                 cardPositions.begin()));
int lastVis = std::min((int)visible.size(),
                       (int)(std::upper_bound(cardPositions.begin(), cardPositions.end(),
                                              (int)scroll + screenWidth - cardX + cardSize + 8) -
                             cardPositions.begin()));

if (coverAsync) {
    auto readyCovers = coverLoader.takeAll();
    int coverRangeStart = std::max(0, std::min(firstVis, (int)visible.size()));
    int coverRangeEnd = std::max(coverRangeStart, std::min(lastVis, (int)visible.size()));
    for (auto &res : readyCovers) {
        if (res.index >= 0 && res.index < (int)iconChecked.size()) {
            if (!diskPrewarmed[res.index] && !apps[res.index].demo &&
                apps[res.index].id != storeId) {
                diskPrewarmed[res.index] = true;
                prewarmDoneCount++;
            }
            if (res.surface) {
                // Не загружаем в GPU обложки вкладки, с которой уже ушли.
                auto begin = visible.begin() + coverRangeStart;
                auto end = visible.begin() + coverRangeEnd;
                if (std::find(begin, end, res.index) == end) {
                    iconChecked[res.index] = false;
                    SDL_FreeSurface(res.surface);
                    continue;
                }
                if (coverAtlas.insert(res.index, res.surface, visible, coverRangeStart, coverRangeEnd)) {
                    redraw = true;
                } else {
                    iconChecked[res.index] = false;
                }
                SDL_FreeSurface(res.surface);
            }
        } else if (res.surface) {
            SDL_FreeSurface(res.surface);
        }
    }
}

Uint32 now = SDL_GetTicks();
if (storeIntroPhase == 1 && now - storeIntroStarted >= 580) {
    storeIntroPhase = 2;
    storeRevealStarted = now;
} else if (storeIntroPhase == 2 && now - storeRevealStarted >= 500) {
    storeIntroPhase = 3;
    storeRevealStarted = now;
} else if (storeIntroPhase == 3 && now - storeRevealStarted >= 180)
    storeIntroPhase = 0;
if (storeIntroPhase)
    redraw = true;
// После перезапуска ждем подключения сети перед продолжением загрузки.
if (downloadsRestoreNotBefore && SDL_TICKS_PASSED(SDL_GetTicks(), downloadsRestoreNotBefore) &&
    !pausedDownloadsRestored && updateAsync && deviceStatus.network == 1) {
    pausedDownloadsRestored = true;
    updates.restorePausedDownload();
}

// Экран обновляем при изменении очереди, а во время загрузки или установки — 10 раз в секунду.
// Ожидание повтора после сбоя перерисовки не требует. Завершенные задания забираем отдельно, чтобы пересканировать библиотеку и обновить карточки.
{
    size_t state = updates.uiState(updatesWorking);
    if (state != updatesUiState || (updatesWorking && (Uint32)(now - lastPresent) >= updatesRedrawMs))
        redraw = true;
    updatesUiState = state;
}
std::vector<std::pair<std::string, bool>> updateResults;
// Новая установка видна в библиотеке, даже если раньше приложение скрывали и удалили в обход Horizon.
auto showNewInstall = [&](const std::string &id) {
    if (std::none_of(apps.begin(), apps.end(),
                     [&](const App &a) { return !a.isVpk && a.id == id; }))
        setHidden(id, false);
};
// После успешной установки переносим иконку в кеш установленного приложения, очищаем временные файлы и обновляем сведения библиотеки.
if (updates.takeCompleted(updateResults)) {
    bool activityUpdated = false;
    for (const auto &result : updateResults) {
        if (result.first == selfTitleId) {
            selfPackageReady = result.second;
            announce(result.second ? (russianUi ? "Horizon сохранён в ux0:vpk"
                                                : "Horizon saved to ux0:vpk")
                                   : (russianUi ? "Не удалось скачать Horizon"
                                                : "Could not download Horizon"));
            continue;
        }
        auto storeCard = storePendingCards.find(result.first);
        if (storeCard != storePendingCards.end()) {
            App card = storeCard->second;
            storePendingCards.erase(storeCard);
            removeStoreCardCover(result.first);
            if (result.second) {
                if (coverAsync)
                    coverLoader.pauseAndWait();
                bool iconCached = cacheVpkIconForInstalledApp(card);
                if (!iconCached) {
                    auto release = std::find_if(
                        storeReleases.begin(), storeReleases.end(),
                        [&](const StoreRelease &r) { return r.id == card.packageTitleId; });
                    if (release != storeReleases.end())
                        iconCached = cacheStoreIconAsCover(card.packageTitleId, *release, storeAssetDir);
                }
                if (!iconCached)
                    startupMark("store.install.icon.missing", card.packageTitleId.c_str());
                if (coverAsync)
                    coverLoader.resume();
                removeInstalledArchive(card.packagePath);
                pendingInstalledTitleId = card.packageTitleId;
                showNewInstall(pendingInstalledTitleId);
                // Повторная распаковка данных не меняет само приложение: если его уже
                // обновили, старая версия из задания снова вызвала бы обновление.
                const bool updatedSince =
                    std::any_of(apps.begin(), apps.end(), [&](const App &a) {
                        return !a.isVpk && a.id == card.packageTitleId &&
                               versionIsNewer(a.version, card.packageVersion);
                    });
                if (!updatedSince)
                    storeVersions.record(card.packageTitleId, card.packageVersion);
                if (touchActivity(launchHistory, card.packageTitleId)) {
                    activityUpdated = true;
                    saveHistory(historyPath, launchHistory);
                }
            } else {
                announce(russianUi ? "Не удалось завершить установку"
                                   : "Installation could not be completed");
            }
            if (libAsync)
                libLoader.request(library, effectiveCachePath, true);
            continue;
        }
        auto appIt = std::find_if(apps.begin(), apps.end(),
                                  [&](const App &a) { return a.id == result.first; });
        std::string installedPackage = updates.takeInstalledPackage(result.first);
        if (!installedPackage.empty() && (appIt == apps.end() || !appIt->isVpk))
            removeInstalledArchive(installedPackage);
        if (result.second) {
            const std::string activityId =
                appIt != apps.end() && appIt->isVpk ? appIt->packageTitleId : result.first;
            if (activityId != storeId && touchActivity(launchHistory, activityId)) {
                activityUpdated = true;
                saveHistory(historyPath, launchHistory);
            }
        }
        if (appIt == apps.end() && result.second) {
            if (libAsync)
                libLoader.request(library, effectiveCachePath, true);
        } else if (appIt != apps.end() && result.second) {
            if (appIt->isVpk) {
                if (coverAsync)
                    coverLoader.pauseAndWait();
                bool iconCached = cacheVpkIconForInstalledApp(*appIt);
                if (coverAsync)
                    coverLoader.resume();
                removeInstalledArchive(appIt->packagePath);
                if (!iconCached) {
                    App installed = *appIt;
                    installed.id = appIt->packageTitleId;
                    installed.isVpk = false;
                    removeTree(artPath(installed, "covers"));
                }
                pendingInstalledTitleId = appIt->packageTitleId;
                showNewInstall(pendingInstalledTitleId);
                notice.clear();
                noticeUntil = 0;
                if (libAsync)
                    libLoader.request(library, effectiveCachePath, true);
            } else {
                // Каталог мог обновиться во время установки, поэтому берем версию задания.
                std::string installedVersion = updates.takeInstalledVersion(appIt->id);
                if (installedVersion.empty())
                    installedVersion = appIt->latestVersion;
                appIt->version = installedVersion;
                storeVersions.record(appIt->id, installedVersion);
#ifdef __vita__
                appIt->dirMtime = readDirMtime("ux0:app/" + appIt->id);
#endif
                // Сохраняем поля SFO без отображаемых метаданных.
                auto rawCache = loadAppsCacheMap(effectiveCachePath);
                auto raw = rawCache.find(appIt->id);
                if (raw != rawCache.end()) {
                    raw->second.version = appIt->version;
                    raw->second.dirMtime = appIt->dirMtime;
                    std::vector<App> rawApps;
                    rawApps.reserve(rawCache.size());
                    for (auto &entry : rawCache)
                        rawApps.push_back(std::move(entry.second));
                    saveAppsCache(effectiveCachePath, rawApps);
                }
            }
        } else if (!result.second)
            announce(
                tr(appIt != apps.end() && appIt->isVpk ? "Installation failed" : "Update failed"));
        updates.clearFinishedProgress(result.first);
    }
    if (activityUpdated)
        refreshActivityOrder();
    redraw = true;
}
#ifdef __vita__
// PS обычно перехватывается оболочкой. Если бит доступен, ставим загрузки
// на паузу. Снятие бита само по себе не означает возврат из меню.
if (!storeKeyboardOpen) {
    SceCtrlData padState{};
    if (sceCtrlPeekBufferPositiveExt(0, &padState, 1) > 0 &&
        (padState.buttons & SCE_CTRL_PSBUTTON))
        pauseDownloadsForSystemUi();
}
#endif
// Долгая пауза обычно означает выход Vita из сна.
// Перезапускаем FTP: старый сокет может числиться активным после отключения.
if ((Uint32)(now - previousLoopTick) > 10000) {
    clocks.restore();
    redraw = true;
    ftpRestartPending = true;
    lastInput = now;
    if (idleDisplayOff) {
        idleDisplayOff = false;
        redraw = true;
    }
}
previousLoopTick = now;
#ifdef __vita__
if (ftpRestartPending) {
    ftpRestartPending = false;
    deviceStatus = readDeviceStatus();
    if (ftpEnabled()) {
        ftp.stop();
        ftp.retryAt = 0;
        ftp.update(deviceStatus);
    } else
        ftp.stop();
    nextStatusUpdate = now + 3000;
    redraw = true;
}
#endif
const bool ftpWasReceiving = ftp.receiving;
if (ftp.sample() && (ftp.uploading || ftp.receiving || ftpWasReceiving))
    redraw = true;
if (!ftp.finishedPackages.empty()) {
    for (const auto &file : ftp.finishedPackages)
        // Сервер удаляет неполный файл после обрыва.
        if (UpdateService::fileSize(file.path) > 0)
            announce((russianUi ? "Получен " : "Received ") + file.path.substr(file.path.find_last_of('/') + 1));
    ftp.finishedPackages.clear();
    redraw = true;
}
// Сервер для браузера нужен открытому экрану передачи, начатой загрузке и открытой странице.
{
    static bool shownRunning = false;
    static std::string shownName;
    bool suspended = false;
#ifdef __vita__
    suspended = powerSuspended;
#endif
    suspended = suspended || sleepSoon;
    if (suspended)
        webTransfer.stopping = true;
    else
        webTransfer.update(deviceStatus, transferOpen && settingsOpen);
    localName.update(deviceStatus, (ftp.running || webTransfer.running) && !suspended);
    const std::string name = localName.name();
    const bool running = webTransfer.running;
    if (webTransfer.sample() || running != shownRunning || name != shownName)
        redraw = true;
    shownRunning = running;
    shownName = name;
}
if (webTransfer.ftpRequested.exchange(false)) {
    ftpForSession = true;
    ftpWokenAt = SDL_GetTicks();
    ftp.retryAt = 0;
    redraw = true;
}
if (webTransfer.running && (!webTransfer.statusAt || now - webTransfer.statusAt >= 500)) {
    webTransfer.statusAt = now;
    webTransfer.publishStatus(webStatus());
}
bool webPackagesReceived = false;
for (const auto &package : webTransfer.takeFinished()) {
    webPackagesReceived = true;
    storageInfo = readStorageInfo();
    announce((russianUi ? "Получен " : "Received ") + package.name);
    redraw = true;
}
#ifdef __vita__
// Каждая завершённая передача отодвигает сканирование. Счётчик замечает
// даже короткие загрузки между двумя опросами интерфейса.
static unsigned int lastFtpUploadGeneration = 0;
static Uint32 ftpPackageScanAt = 0;
unsigned int uploadGeneration = ftpvita_get_upload_generation();
if (uploadGeneration != lastFtpUploadGeneration) {
    lastFtpUploadGeneration = uploadGeneration;
    ftpPackageScanAt = now + 3500;
}
if (webPackagesReceived)
    ftpPackageScanAt = now + 500;
if (ftpPackageScanAt && SDL_TICKS_PASSED(now, ftpPackageScanAt) && !ftp.uploading &&
    libAsync && libLoader.requestPackages(apps)) {
    ftpPackageScanAt = 0;
    startupMark("ftp.vpk.rescan.requested");
}
#endif
static bool previousUpload = false;
if (previousUpload != ftp.uploading) {
    if (previousUpload && !ftp.uploading) {
        storageInfo = readStorageInfo();
    }
    previousUpload = ftp.uploading;
    redraw = true;
}

// Пока открыт ввод текста, таймеры экрана и автосна не отсчитываются.
bool textEntryActive = renameOpen || (storeOpen && storeKeyboardOpen);
if (textEntryActive && idleDisplayOff) {
    idleDisplayOff = false;
    redraw = true;
}
// Удерживаемое направление также считается активностью пользователя.
if (textEntryActive || keyRepeat.direction || padRepeat.direction)
    lastInput = now;
// Затемнение экрана и автосон рассчитываются независимо. Выключенный экран сам по себе не означает переход системы в сон.
// Старые индексы сохраняем для совместимости с существующими настройками.
const Uint32 dimDelays[] = {0, 3000, 10000, 30000, 60000, 5000};
Uint32 dimDelay = dimDelays[settings.values[5]];
bool screenDimmed = !textEntryActive && dimDelay > 0 && (Uint32)(now - lastInput) >= dimDelay;
if (screenDimmed != wasDimmed) {
    wasDimmed = screenDimmed;
    redraw = true;
}
// Затемнение занимает одну секунду, пробуждение остается мгновенным.
float dimProgress = screenDimmed ? std::min(1.f, (float)((Uint32)(now - lastInput) - dimDelay) / 1000.f) : 0.f;
bool idleBlackFading = idleDisplayOff && (Uint32)(now - idleBlackStarted) < 1000u;
static bool wasIdleBlackFading = false, wasDimFading = false;
if ((screenDimmed && dimProgress < 1.f) || wasDimFading || idleBlackFading || wasIdleBlackFading)
    redraw = true;
wasIdleBlackFading = idleBlackFading;
wasDimFading = screenDimmed && dimProgress < 1.f;
bool oledOff = idleDisplayOff && !idleBlackFading;

// Активная передача удерживает систему от автосна. Подключенный клиент также препятствует отключению FTP по бездействию.
bool ftpClientConnected = false;
#ifdef __vita__
ftpClientConnected = ftpvita_get_client_count() > 0;
#endif
// Открытый экран передачи не дает уснуть не дольше 10 минут без действий.
bool ftpActivity = ftp.uploading || webTransfer.receiving ||
                   (transferOpen && (Uint32)(now - lastInput) < 600000u);
#ifdef __vita__
ftpActivity = ftpActivity || ftpvita_get_transfer_count() > 0;
#endif
const Uint32 ftpIdleDelays[] = {15000, 60000, 180000, 300000, 600000, 0};
Uint32 ftpIdleTimeout = ftpIdleDelays[settings.ftpIdleTimeout];
// Кнопка на странице в браузере считается действием так же, как нажатие на приставке.
const Uint32 ftpUsedAt =
    ftpWokenAt && (Sint32)(ftpWokenAt - lastInput) > 0 ? ftpWokenAt : lastInput;
bool ftpIdle = ftpIdleTimeout > 0 && (Sint32)(now - ftpUsedAt) >= (Sint32)ftpIdleTimeout && !ftp.uploading
               && !ftpClientConnected;
ftpIdle = ftpIdle || sleepSoon;
if (ftpEnabled()) {
    if (ftpIdle) {
        if (ftp.running) {
            ftp.stop();
            redraw = true;
        }
    } else if (!ftp.running && deviceStatus.network == 1) {
        ftp.update(deviceStatus);
        if (ftp.running)
            redraw = true;
    }
}

if (firstUiPresentLogged && (!storageInitialized || SDL_TICKS_PASSED(now, nextStorageUpdate))) {
    if (!storageInitialized)
        startupLog.mark("storage.info.read.begin");
    StorageInfo updatedStorage = readStorageInfo();
    if (!storageInitialized) {
        storageInitialized = true;
        startupLog.mark("storage.info.read.done");
    }
    nextStorageUpdate = now + 15000;
    if (updatedStorage.freeBytes != storageInfo.freeBytes ||
        updatedStorage.totalBytes != storageInfo.totalBytes) {
        storageInfo = updatedStorage;
        redraw = true;
    }
}

if (SDL_TICKS_PASSED(now, nextStatusUpdate)) {
#ifdef __vita__
    if (!networkBootstrap.isFinished()) {
        nextStatusUpdate = now + 100;
    } else {
#endif
        if (!firstDeviceStatusLogged)
            startupLog.mark("device.status.first.read.begin");
        DeviceStatus updated = readDeviceStatus();
        if (!firstDeviceStatusLogged) {
            startupLog.mark("device.status.first.read.done");
            firstDeviceStatusLogged = true;
        }
        Uint32 statusInterval = screenDimmed ? 5000u : (ftpIdle ? 15000u : 3000u);
        nextStatusUpdate = now + statusInterval;
        updated.airplaneMode |= previewPlane;
        if (updated.battery != deviceStatus.battery || updated.network != deviceStatus.network ||
            wifiBars(updated.wifiPercent) != wifiBars(deviceStatus.wifiPercent) ||
            updated.charging != deviceStatus.charging ||
            updated.powerOnline != deviceStatus.powerOnline ||
            updated.airplaneMode != deviceStatus.airplaneMode || updated.ip != deviceStatus.ip)
            redraw = true;
        if (updated.powerOnline != deviceStatus.powerOnline)
            sleepPowerChanged = now;
        deviceStatus = updated;
        std::string previousAddress = ftp.address;
        if (ftpEnabled() && !ftpIdle)
            ftp.update(deviceStatus);
        else
            ftp.stop();
        if (previousAddress != ftp.address)
            redraw = true;
#ifdef __vita__
    }
#endif
}

// Сняли с зарядки: автоматические загрузки и установки останавливаем. Поставили обратно: продолжаем.
if (firstDeviceStatusLogged)
    updates.holdAutomatic(
        settings.autoDownloadUpdates == autoOnCharge && !deviceStatus.powerOnline,
        settings.autoInstallUpdates == autoOnCharge && !deviceStatus.powerOnline);
{
    // Пока открыты настройки, значения еще могут перебирать.
    static int autoUpdatesOpen = 0;
    const int open = pausedDownloadsRestored && !settingsOpen && deviceStatus.network == 1
                         ? (autoUpdateAllowed(settings.autoDownloadUpdates) ? 1 : 0) |
                               (autoUpdateAllowed(settings.autoInstallUpdates) ? 2 : 0)
                         : 0;
    if (open & ~autoUpdatesOpen)
        queueAvailableUpdates();
    autoUpdatesOpen = open;
}

bool libScanning = libAsync && libLoader.isBusy();
bool metaScanning = metaAsync && metaSync.isBusy();
if (networkChecksReady && metaAsync && SDL_TICKS_PASSED(now, nextMetaSyncAt) && !metaSync.isBusy() && !updates.busy() &&
    !libScanning && deviceStatus.network == 1 && !ftp.uploading && !apps.empty()) {
    nextMetaSyncAt = now + 15u * 60u * 1000u;
    lastMetaSyncTime = (int64_t)time(nullptr);
    writeMetaCheckTime(metaCheckPath, lastMetaSyncTime);
    metaSync.request(metaCachePath, apps);
}

if (coverAsync && !libScanning && !screenDimmed && (Uint32)(now - lastInput) >= prewarmIdleMs) {
    if (!coverLoader.isBusy()) {
        for (size_t i = 0; i < apps.size(); ++i) {
            if (!diskPrewarmed[i]) {
                diskPrewarmed[i] = true;
                prewarmDoneCount++;
                coverLoader.request((int)i, apps[i], true);
                break;
            }
        }
    }
}

// Автосон: свое время стоит в системном таймере, и усыпляет приставку система. Прямой запрос сна
// пробовали: приставка иногда зависала, не уснув. Незадолго до срока экран гаснет, Horizon закрывает
// сеть. Фоновые операции и питание от сети удерживают от сна, экран при
// этом черный.
const Uint32 sleepDelays[] = {0, 60000, 180000, 300000, 600000, 900000};
systemTimers.chooseSleep((int)(sleepDelays[settings.values[7]] / 1000u));
// Гаснем чуть раньше: экран успевает потемнеть до подготовки ко сну.
// При «Как в системе» тоже: фоновая работа не дает системе погасить экран самой.
#ifdef __vita__
const Uint32 sleepAfter = systemTimers.sleepMs;
#else
const Uint32 sleepAfter = sleepDelays[settings.values[7]];
#endif
Uint32 sleepDelay = deviceStatus.powerOnline || sleepAfter <= sleepPrepareMs + 2000u
                        ? 0
                        : sleepAfter - sleepPrepareMs - 2000u;
#ifdef __vita__
// Без сети очередь только ждет, поэтому она не должна разряжать батарею.
bool queueNeedsPower = updatesWorking || (updates.busy() && deviceStatus.network == 1);
bool preventSystemSleep = textEntryActive || deviceStatus.powerOnline ||
                          (queueNeedsPower && !systemUiPausedDownloads) || ftpActivity ||
                          uninstaller.thread || updaterSetup.installing.load();
// sceKernelPowerLock не годится: система все равно усыпляла приставку посреди передачи, а после
// снятия могла не уснуть до конца. Поэтому, пока спать нельзя, сбрасываем ее отсчет.
if (preventSystemSleep) {
    sleepBlockedAt = now;
    if (SDL_TICKS_PASSED(now, nextPowerTick)) {
        nextPowerTick = now + 2000;
        const int result = sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
        static int lastResult = 1;
        if (result != lastResult) {
            lastResult = result;
            char detail[24];
            std::snprintf(detail, sizeof detail, "rc=%08X", (unsigned)result);
            startupLog.mark("power.sleep.tick", detail);
        }
    }
}
{
    static bool blocked = false;
    if (blocked != preventSystemSleep) {
        blocked = preventSystemSleep;
        char detail[96];
        std::snprintf(detail, sizeof detail, "text=%d power=%d queue=%d ftp=%d other=%d", textEntryActive,
                      deviceStatus.powerOnline, queueNeedsPower && !systemUiPausedDownloads, ftpActivity,
                      uninstaller.thread || updaterSetup.installing.load());
        startupLog.mark(blocked ? "power.sleep.blocked" : "power.sleep.allowed", detail);
    }
    // Отсчет системы идет от последнего нажатия или от конца фоновой работы. Готовимся с запасом.
    const Uint32 idle = std::min((Uint32)(now - lastInput), (Uint32)(now - sleepBlockedAt));
    const bool soon = systemTimers.sleepMs > sleepPrepareMs && !preventSystemSleep &&
                      idle >= systemTimers.sleepMs - sleepPrepareMs;
    static Uint32 soonAt = 0;
    static bool prepared = false;
    if (soon != sleepSoon) {
        sleepSoon = soon;
        soonAt = now;
        prepared = false;
        startupLog.mark(soon ? "power.sleep.prepare" : "power.sleep.prepare.cancelled");
        if (!soon && !powerSuspended)
            startupLog.release(false);
        redraw = redraw || !soon;
    }
    // Сеть закрыта: дальше до самого сна на карту не пишем.
    const Uint32 waited = now - soonAt;
    if (soon && !prepared &&
        ((waited >= 2000u && ftp.stopFinished() && !ftp.running && !localName.thread &&
          (!webTransfer.thread || webTransfer.done)) ||
         waited >= 10000u)) {
        prepared = true;
        startupLog.mark("power.sleep.ready", waited >= 10000u ? "timeout" : "");
        startupLog.hold();
    }
}
#endif
if (!textEntryActive && !sleepSoon && sleepDelay > 0 && !idleDisplayOff && (Uint32)(now - lastInput) >= sleepDelay &&
    (Uint32)(now - sleepPowerChanged) >= sleepDelay) {
    // Черный кадр оставляет управление дисплеем системе Vita.
    idleDisplayOff = true;
    idleBlackStarted = now;
    redraw = true;
    startupLog.mark("power.screen.black.begin");
}

// Перерисовываем статичные элементы только при изменении минут, фазы зарядки или видимости уведомления.
int64_t minute = (int64_t)time(nullptr) / 60;
if (!oledOff && minute != displayedMinute) {
    displayedMinute = minute;
    redraw = true;
}
int chargePhase =
    deviceStatus.charging && !screenDimmed ? (int)((now / 400) % 4) : -1;
if (chargePhase != displayedChargePhase) {
    displayedChargePhase = chargePhase;
    redraw = true;
}
bool noticeVisible = noticeUntil != 0 && !SDL_TICKS_PASSED(now, noticeUntil);
if (noticeVisible != noticeWasVisible) {
    noticeWasVisible = noticeVisible;
    redraw = true;
}
if (testIdle && SDL_TICKS_PASSED(now, idleTestStart + 1000)) {
    bool ok = idleTestFrames <= 3;
    fprintf(stderr, "idle: %s (%d redraws/s)\n", ok ? "PASS" : "FAIL", idleTestFrames);
    resultCode = ok ? 0 : 2;
    break;
}
if (quit)
    break;
