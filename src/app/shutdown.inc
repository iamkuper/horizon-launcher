// Освобождение ресурсов при завершении.
// Перед выходом возвращаем системные частоты и останавливаем фоновые службы. Рабочие потоки завершаются до глобальной очистки curl.
startupLog.mark("process.shutdown.begin");
traceAppTransition("process.shutdown.begin");
appClosing.store(true);
clocks.restore();
systemTimers.returnDim();
ftp.stop();
webTransfer.stop();
localName.stop();
storeCatalogSync.close();
storeIconLoader.close();
selfUpdateCheck.close();
updaterSetup.close();
uninstaller.finish();
appSizes.close();
pluginCheck.close();
trophyLoader.close();
updates.close();
metaSync.close();
coverLoader.close();
libLoader.close();
psvitaAlivePrep.finish();
coverAtlas.clear();
#ifdef __vita__
if (trophyDb) {
    sqlite3_close(trophyDb);
    trophyDb = nullptr;
    std::remove(HORIZON_DATA_DIR "/trophy.db.copy");
}
// Сеть выключаем только после полной остановки FTP.
for (int i = 0; i < 300 && !ftp.stopFinished(); ++i)
    sceKernelDelayThread(10 * 1000);
const bool ftpClosed = ftp.stopFinished();
traceAppTransition("shutdown.workers.done", ftpClosed ? "" : "ftp still running");
curl_global_cleanup();
if (ftpClosed)
    networkBootstrap.close();
#endif
clearTaskIcons();
for (SDL_Texture *texture : storeCardTextures)
    if (texture)
        SDL_DestroyTexture(texture);
for (SDL_Texture *texture : storeTitleIcons)
    if (texture)
        SDL_DestroyTexture(texture);
for (auto &entry : storeGalleryTextures)
    SDL_DestroyTexture(entry.second);
if (storeFadeTexture)
    SDL_DestroyTexture(storeFadeTexture);
if (storeFooterFadeTexture)
    SDL_DestroyTexture(storeFooterFadeTexture);
if (searchIconTexture)
    SDL_DestroyTexture(searchIconTexture);
if (storeIntroIcon)
    SDL_DestroyTexture(storeIntroIcon);
if (storeIntroGradient)
    SDL_DestroyTexture(storeIntroGradient);
if (profileIcon)
    SDL_DestroyTexture(profileIcon);
if (bgMask)
    SDL_DestroyTexture(bgMask);
if (packageBadgeTexture)
    SDL_DestroyTexture(packageBadgeTexture);
if (updateBadgeTexture)
    SDL_DestroyTexture(updateBadgeTexture);
if (syncIconTexture)
    SDL_DestroyTexture(syncIconTexture);
if (clockTagTexture)
    SDL_DestroyTexture(clockTagTexture);
if (trophyTagTexture)
    SDL_DestroyTexture(trophyTagTexture);
SDL_DestroyTexture(fontTex);
if (pad)
    SDL_GameControllerClose(pad);
SDL_DestroyRenderer(renderer);
startupLog.mark("renderer.destroyed");
SDL_DestroyWindow(window);
#ifdef __vita__
powerLifecycle.stop();
#endif
SDL_Quit();
startupLog.mark("process.shutdown");
startupLog.close();
startupTrace = nullptr;
perfTrace.close();
#ifdef __vita__
if (powerSleepLock)
    sceKernelPowerUnlock(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
// Запускает Horizon заново. Если FTP так и не закрылся, только выходим:
// перезапуск с живым сетевым потоком зависает.
auto restartProcess = [&]() {
    if (!ftpClosed) {
        traceAppTransition("restart.skipped", "ftp");
        sceKernelExitProcess(0);
    }
    traceAppTransition("restart.request");
    const int result = sceAppMgrLoadExec("app0:eboot.bin", nullptr, nullptr);
    if (result >= 0)
        // Система завершает процесс сама. Выход раньше нее отменил бы перезапуск.
        sceKernelDelayThread(10 * 1000 * 1000);
    char detail[32];
    std::snprintf(detail, sizeof detail, "result=%08X", (unsigned)result);
    traceAppTransition("restart.failed", detail);
    sceKernelExitProcess(0);
};
#endif
#ifdef __vita__
// Все уже закрыто и записано, поэтому процесс завершаем сразу.
if (exitRequested) {
    if (pluginRestart) {
        traceAppTransition("console.restart");
        restartConsole(pluginCheck.state.load() == PluginSetup::current);
    }
    traceAppTransition("launcher.exit", "livearea");
    sceKernelExitProcess(0);
}
#endif
if (restartRequested) {
#ifdef __vita__
    restartProcess();
#else
    execv(argv[0], argv);
    std::perror("Horizon restart failed");
#endif
    return 1;
}
// Полный сброс выполняется после остановки потоков и закрытия журналов.
if (fullResetRequested) {
#ifdef __vita__
    bool updatesRemoved = removeTree(UpdateService::root());
    if (!removeTree(HORIZON_DATA_DIR "") || !updatesRemoved)
        std::fprintf(stderr, "Could not completely remove Horizon data\n");
    sceIoMkdir(HORIZON_DATA_DIR "", 0777);
    restartProcess();
    return 1;
#else
    // На Mac сохраняем поставляемые с проектом изображения и каталоги.
    const char *files[] = {"settings.txt", "categories.txt", "categories.txt.names", "categories.txt.hidden", "psvitaalive_cache.tsv", "last_launches.txt",
                           "resume_selection.txt", "playtime.tsv", "play_session.txt",
                           "apps_cache.tsv", "meta_cache.tsv", "meta_check_time.txt", "self_update.tsv",
                           "store_versions.tsv", "performance.log", "build/update_resume.tsv",
                           "build/update_queue.tsv", "build/updates/declined.tsv"};
    for (const char *file : files)
        for (const char *suffix : {"", ".bak", ".tmp"})
            std::remove((std::string(file) + suffix).c_str());
    std::error_code error;
    std::filesystem::remove_all("data/store_icons", error);
    std::filesystem::remove_all("assets/custom_covers", error);
    for (const auto &path : {UpdateService::root(), UpdateService::pausedDirectory(),
                             UpdateService::incompleteDirectory()})
        std::filesystem::remove_all(path, error);
    execv(argv[0], argv);
    std::perror("Horizon restart failed");
    return 1;
#endif
}
return resultCode;
