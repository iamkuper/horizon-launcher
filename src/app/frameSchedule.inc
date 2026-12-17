// Выбор времени следующего кадра и обработка фоновых задач.
const auto perfUpdateEnd = perfTrace.stamp();
// Собираем признаки фоновой работы для индикатора и выбора частоты кадров. Видимые обложки имеют приоритет при загрузке.
bool coversBusy = coverAsync && coverLoader.isBusy();
bool coversFgBusy = coverAsync && coverLoader.hasForegroundWork();
BackgroundTaskStatus bgTask{};
if (libScanning || metaScanning) {
    bgTask.active = true;
    bgTask.done = 0;
    bgTask.total = 0;
} else if (coversBusy) {
    bgTask.active = true;
    bgTask.done = prewarmDoneCount;
    bgTask.total = prewarmTotalCount;
}
int syncFrame = (bgTask.active && !screenDimmed) ? (int)(now / 33u) : -1;
if (syncFrame != prevSyncFrame) {
    prevSyncFrame = syncFrame;
    redraw = true;
}

// Повышаем частоты при подготовке видимых данных и установке пакетов.
// Во время FTP-передачи сохраняем системные настройки частот.
PowerClocks::Mode prevMode = clocks.mode;
if (ftp.uploading || webTransfer.receiving) {
    // После восстановления не опрашиваем и не выставляем частоты на каждом кадре.
    if (clocks.mode != PowerClocks::modeUnknown)
        clocks.restore();
} else {
    const UpdateProgress powerProgress = updates.snapshot();
    const bool installing = powerProgress.phase == 2 || powerProgress.phase == 5;
    // Поток каталога существует только после запуска синхронизации; isDone читает флаг под мьютексом.
    bool storeSyncActive = storeCatalogSync.thread && !storeCatalogSync.isDone();
    bool boost = libScanning || metaScanning || coversFgBusy || storeSyncActive;
    bool isIdle = (Uint32)(now - lastInput) >= clockIdleMs && !bgAnimating && !noticeVisible &&
                  !coversBusy && !libScanning && !metaScanning && !textEntryActive && !storeIntroPhase;
    clocks.update(isIdle, boost, installing, screenDimmed && dimProgress >= 1.f);
}
if (clocks.mode != prevMode && !screenDimmed)
    redraw = true;

if (showStats && !screenDimmed && SDL_TICKS_PASSED(now, statsNext)) {
    statsFps = (int)std::round(statsFrames * 1000. / std::max<Uint32>(1, now - statsFrom));
    statsFrames = 0;
    statsFrom = now;
    statsNext = now + 1000;
    redraw = true;
}
// Рендерер Vita GXM обновляет системную клавиатуру в RenderPresent.
// Пока клавиатура открыта, продолжаем выводить кадры,
// чтобы ввод и закрытие диалога работали.
if (storeIntroPhase || renameOpen || (storeOpen && storeKeyboardOpen))
    redraw = true;
// При приглушении объединяем изменения и выводим не чаще одного кадра в секунду.
// Первый затемненный кадр и пробуждение показываем сразу. Опрос кнопок остается быстрым.
if (screenDimmed && lastPresentedDimmed && !shot && dimProgress >= 1.f && !idleBlackFading) {
    dimRedrawPending = dimRedrawPending || redraw;
    redraw = dimRedrawPending && (Uint32)(now - lastPresent) >= 1000u;
} else if (!screenDimmed) {
    dimRedrawPending = false;
}
// Перед самым сном кадры не выводим: экран уже гаснет. Нажатие отменяет подготовку.
if (sleepSoon && !idleBlackFading)
    redraw = false;
// Если кадр не изменился, ждем ближайшего события или таймера. Это уменьшает нагрузку на CPU и GPU в простое.
if (!redraw) {
    int waitMs = 3000;
    auto limitWait = [&](Uint32 deadline) {
        int remaining = (int)(deadline - now);
        waitMs = std::min(waitMs, std::max(1, remaining));
    };
    if (showStats && !screenDimmed)
        limitWait(statsNext);
    if (screenDimmed && dimRedrawPending)
        limitWait(lastPresent + 1000u);
    if (networkChecksNotBefore && !networkChecksReady)
        limitWait(networkChecksNotBefore);
    if (downloadsRestoreNotBefore && !pausedDownloadsRestored &&
        !SDL_TICKS_PASSED(now, downloadsRestoreNotBefore))
        limitWait(downloadsRestoreNotBefore);
    limitWait(nextStatusUpdate);
    limitWait(nextStorageUpdate);
    if (!clocks.low)
        limitWait(lastInput + clockIdleMs);
    if (!screenDimmed && (Uint32)(now - lastInput) < prewarmIdleMs)
        limitWait(lastInput + prewarmIdleMs);
    if (ftpEnabled() && ftp.running && !ftp.uploading) {
        if (ftpIdleTimeout > 0)
            limitWait(ftpUsedAt + ftpIdleTimeout);
    }
    if (ftp.uploading)
        limitWait(ftp.statsAt + 500);
    if (transferOpen || webTransfer.thread)
        limitWait(now + 250u);
#ifdef __vita__
    if (ftpPackageScanAt && !SDL_TICKS_PASSED(now, ftpPackageScanAt))
        limitWait(ftpPackageScanAt);
#endif
    if (updatesWorking && !screenDimmed)
        limitWait(lastPresent + updatesRedrawMs);
    else if (updates.busy())
        limitWait(now + 500u);
    if (bgTask.active && !screenDimmed)
        limitWait(now + (33 - now % 33));
    if (!screenDimmed && dimDelay)
        limitWait(lastInput + dimDelay);
    if (sleepDelay > 0 && !idleDisplayOff && !sleepSoon) {
        Uint32 elapsed = std::min((Uint32)(now - lastInput), (Uint32)(now - sleepPowerChanged));
        limitWait(now + (elapsed >= sleepDelay ? 0 : sleepDelay - elapsed));
    }
    if (noticeVisible)
        limitWait(noticeUntil);
    if (keyRepeat.direction)
        limitWait(keyRepeat.next);
    if (padRepeat.direction)
        limitWait(padRepeat.next);
    // Аналоговый стик Vita опрашивается напрямую, даже если SDL не прислал событие.
#ifdef __vita__
    limitWait(now + 33u);
#endif
    if (stickRepeat.direction)
        limitWait(stickRepeat.next);
    if (storeOpen && !storeKeyboardOpen && storeNavRepeat)
        limitWait(nextStoreNavRepeat);
    if (storeOpen && !storeKeyboardOpen && storeCategoryRepeat)
        limitWait(nextStoreCategoryRepeat);
    if (deviceStatus.charging && !screenDimmed)
        limitWait(now + (400 - now % 400));
    if (!oledOff) {
        time_t wall = time(nullptr);
        if (wall >= 0)
            waitMs = std::min(waitMs, (int)((60 - wall % 60) * 1000));
    }
    if (testIdle)
        limitWait(idleTestStart + 1000);
    frameContinuous = false;
    sleepUntilEvent(waitMs, clocks.low, screenDimmed);
    continue;
}
