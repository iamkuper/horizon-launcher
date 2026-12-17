// Отрисовка текущего экрана.
const auto perfRenderStart = perfTrace.stamp();
// Все элементы кадра используют один снимок прогресса рабочего потока.
const UpdateProgress frameUpdate = oledOff ? UpdateProgress{} : updates.snapshot();
firstRender = false;
if (testIdle && SDL_TICKS_PASSED(now, idleTestStart))
    idleTestFrames++;

// При полностью погашенном экране выводим черный кадр. В обычном режиме сначала рисуем фон, затем содержимое поверх него.
if (oledOff) {
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
} else {
    if (bgMask) {
        SDL_SetTextureColorMod(bgMask, (Uint8)std::round(bgCurR), (Uint8)std::round(bgCurG),
                               (Uint8)std::round(bgCurB));
        SDL_RenderCopy(renderer, bgMask, nullptr, nullptr);
    } else {
        SDL_SetRenderDrawColor(renderer, 8, 15, 22, 255);
        SDL_RenderClear(renderer);
    }
    // Анимация магазина перемещает логотип к центру и плавно проявляет градиентный фон.
    footerRight = 260;
    // Иконка строки списка. Пока картинки нет, рисуем первую букву названия.
    auto rowIcon = [&](const SDL_Rect &iconBox, const std::string &id, const std::string &title) {
        if (SDL_Texture *icon = taskIcon(id)) {
            SDL_RenderCopy(renderer, icon, nullptr, &iconBox);
            return;
        }
        const SDL_Color tint = color(hashstr(id));
        roundRect(iconBox.x, iconBox.y, iconBox.w, iconBox.h, 4,
                  {(Uint8)(tint.r / 2), (Uint8)(tint.g / 2), (Uint8)(tint.b / 2), 255});
        const char *end = title.c_str();
        if (*end)
            nextChar(end);
        const std::string letter(title.c_str(), end - title.c_str());
        text(iconBox.x + (iconBox.w - textWidth(letter, 20)) / 2, iconBox.y + 9, letter, 20,
             {235, 242, 247, 220});
    };
    if (downloadsOpen) {
        text(50, 26, russianUi ? "Загрузки" : "Downloads", 22, {245, 249, 252, 255}, true);
        drawStatus(deviceStatus, !screenDimmed);
        const auto tasks = downloadTasks();
        if (tasks.empty())
            text(50, downloadsTop + 10, russianUi ? "Загрузок нет" : "No downloads", 18,
                 {215, 227, 237, 220});
        const int first = downloadsFirstRow(), last = std::min((int)tasks.size(), first + downloadsRows);
        for (int i = first; i < last; ++i) {
            const DownloadTask &task = tasks[i];
            const int y = downloadsTop + (i - first) * downloadsStep;
            const int barX = 116, barW = 780;
            if (i == downloadsChoice)
                roundRect(50, y, 860, 58, 7, {0, 0, 0, 105});
            std::string state = taskState(task);
            const bool loading = task.state == DownloadTask::downloading;
            if (loading && task.total)
                state = formatDownloadProgress(task.received, task.total, russianUi);
            const bool receiving = task.state == DownloadTask::receiving;
            if (receiving)
                state = formatReceived(task.received) + " · " + formatSpeed(task.bytesPerSecond);
            const std::string title = taskTitle(task);
            const SDL_Rect iconBox{60, y + 8, 42, 42};
            if (receiving) {
                // Значок приёма по FTP из атласа шрифта.
                roundRect(iconBox.x, iconBox.y, iconBox.w, iconBox.h, 4, {38, 70, 110, 255});
                const SDL_Rect src{864, 1040, 18, 18}, dst{iconBox.x + 9, iconBox.y + 9, 24, 24};
                SDL_SetTextureColorMod(fontTex, 255, 255, 255);
                SDL_SetTextureAlphaMod(fontTex, 235);
                SDL_RenderCopy(renderer, fontTex, &src, &dst);
                if (!task.total)
                    text(barX, y + 35, fitTextToWidth(task.path, 11, barW - 50), 11, {205, 220, 230, 170});
            } else
                rowIcon(iconBox, task.id, title);
            text(barX, y + 11, fitTextToWidth(title, 18, barW - 50 - textWidth(state, 15)), 18);
            text(896 - textWidth(state, 15), y + 13, state, 15, {205, 224, 240, 230});
            const bool counted = (loading || receiving) && task.total;
            if (loading || counted || task.state == DownloadTask::installing ||
                task.state == DownloadTask::unpacking) {
                roundRect(barX, y + 44, barW, 5, 2, {4, 10, 18, 190});
                if (counted) {
                    const int fill = (int)(barW * std::min(1.0, (double)task.received / (double)task.total));
                    if (fill > 0)
                        roundRect(barX, y + 44, fill, 5, 2, {65, 145, 255, 255});
                } else {
                    const int travel = barW - 120;
                    const int offset = (int)((SDL_GetTicks() / 4u) % (Uint32)(travel * 2));
                    roundRect(barX + (offset > travel ? travel * 2 - offset : offset), y + 44, 120, 5, 2,
                              {65, 145, 255, 255});
                }
            }
        }
        const DownloadsFooter footer = downloadsFooter(tasks);
        auto hint = [&](int icon, int x, const std::string &label) {
            buttonIcon(icon, x, 501, 18, 210);
            text(x + 25, 501, label, 15, {230, 238, 244, 220});
        };
        if (footer.pause >= 0)
            hint(1, footer.pause, taskPauseLabel(tasks[downloadsChoice]));
        if (footer.cancel >= 0)
            hint(5, footer.cancel, tr("Cancel"));
        hint(4, footer.back, tr("Back"));
    } else if (storeIntroPhase == 1 || storeIntroPhase == 2) {
        if (!storeIntroGradient)
            storeIntroGradient = createStoreIntroGradient();
        float t = std::min(1.f, (float)(SDL_GetTicks() - storeIntroStarted) / 580.f),
              ease = 1.f - (1.f - t) * (1.f - t) * (1.f - t);
        float fromX = storeIntroFrom.x + storeIntroFrom.w * .5f,
              fromY = storeIntroFrom.y + storeIntroFrom.h * .5f,
              cx = fromX + (screenWidth * .5f - fromX) * ease,
              cy = fromY + (screenHeight * .5f - fromY) * ease;
        Uint8 bgAlpha = (Uint8)std::round(255.f * (storeIntroPhase == 2 ? 1.f : ease));
        if (storeIntroGradient) {
            SDL_SetTextureAlphaMod(storeIntroGradient, bgAlpha);
            SDL_Rect full{0, 0, screenWidth, screenHeight};
            SDL_RenderCopy(renderer, storeIntroGradient, nullptr, &full);
            SDL_SetTextureAlphaMod(storeIntroGradient, 255);
        }
        if (storeIntroIcon) {
            int logoSide = (int)std::round(storeIntroFrom.w + (204.f - storeIntroFrom.w) * ease);
            SDL_Rect logoDst{(int)std::round(cx - logoSide * .5f),
                             (int)std::round(cy - logoSide * .5f), logoSide, logoSide};
            SDL_RenderCopy(renderer, storeIntroIcon, nullptr, &logoDst);
        }
    } else if (storeOpen && storeDetail >= 0 && storeDetail < (int)storeReleases.size()) {
        const auto &release = storeReleases[storeDetail];
        text(50, 26, "Horizon Store", 23, {245, 249, 252, 255}, true);
        drawStatus(deviceStatus, !screenDimmed);
        auto titleLines = buildWrappedLines(release.title, 27, 420, 2);
        int titleCount = std::max(1, (int)titleLines.size());
        int iconSide = 58, titleY = 107 - (58 + (titleCount - 1) * 28) / 2,
            titleX = 50 + iconSide + 12;
        if (storeTitleIcons[storeDetail]) {
            SDL_Rect icon{50, 107 - iconSide / 2, iconSide, iconSide};
            SDL_RenderCopy(renderer, storeTitleIcons[storeDetail], nullptr, &icon);
        } else if (!release.icon.empty()) {
            std::string path = storeIconCachePath(storeAssetDir, release);
            storeIconLoader.request(release.icon, path, release.id, storeTitleIconSize,
                                    storeTitleIconSize, 4);
        }
        for (size_t i = 0; i < titleLines.size(); ++i)
            text(titleX, titleY + (int)i * 28, titleLines[i], 27, {245, 249, 252, 255}, true);
        std::string version = formatStoreVersion(release.version),
                    date = formatStoreDate(release.date, russianUi);
        if (!date.empty())
            text(titleX, titleY + (titleCount - 1) * 28 + 39, date, 14, {193, 211, 225, 220});
        const auto primary = storeAction();
        const std::string &action = primary.second;
        const bool actionBlocked =
            primary.first == StoreAction::busy || primary.first == StoreAction::noSpace;
        // Расширяем кнопку влево, сохраняя правый край в границах контента.
        int actionWidth = std::max(170, textWidth(action, 17) + 48);
        int actionX = 910 - actionWidth;
        if (!version.empty())
            text(actionX - 12 - textWidth(version, 16), 96, version, 16, {235, 243, 250, 240}, true);
        roundRect(actionX, 86, actionWidth, 42, 21,
                  actionBlocked ? SDL_Color{150, 163, 175, 65}
                                                                  : SDL_Color{255, 255, 255, 255});
        text(actionX + (actionWidth - textWidth(action, 17)) / 2, 96, action, 17,
             actionBlocked ? SDL_Color{215, 226, 235, 155}
                                                              : SDL_Color{18, 27, 36, 255},
             true);
        bool showVpk = !release.downloadUrl.empty() || release.sizeBytes > 0,
             showGameData = release.gameFilesBytes > 0;
        bool hasSizeTags = showVpk || showGameData;
        int contentHeight = markdownLineHeight(storeDetailMarkdown) +
                            (storeRequirementsMarkdown.empty()
                                 ? 0
                                 : 44 + markdownLineHeight(storeRequirementsMarkdown)) +
                            (hasSizeTags ? 46 : 0) +
                            (storeGalleryPaths.empty() ? 0 : 16 + galleryH) + 16;
        storeDetailScroll = std::min(storeDetailScroll, std::max(0, contentHeight - 338));
        SDL_Rect bodyClip{50, 150, 860, 338};
        SDL_RenderSetClipRect(renderer, &bodyClip);
        int y = 150 - storeDetailScroll;
        for (const auto &line : storeDetailMarkdown) {
            if (y + line.height >= 150 && y < 488)
                drawMarkdownLine(50, y, line, {220, 231, 240, 235});
            y += line.height;
        }
        if (hasSizeTags) {
            y += 16;
            int x = 50;
            auto sizeTag = [&](const std::string &label, uint64_t bytes) {
                std::string prefix = label + "  ", weight = bytes ? formatStoreSize(bytes) : "-";
                int labelWidth = textWidth(prefix, 15),
                    width = labelWidth + textWidth(weight, 15) + 24;
                roundRect(x, y, width, 30, 5, {0, 0, 0, 110});
                text(x + 10, y + 5, label, 15, {225, 236, 244, 235});
                text(x + 10 + labelWidth, y + 5, weight, 15, {225, 236, 244, 235}, true);
                x += width + 8;
            };
            if (showVpk)
                sizeTag("VPK", release.sizeBytes);
            if (showGameData)
                sizeTag(russianUi ? "Игровые данные" : "Game Data", release.gameFilesBytes);
            y += 30;
        }
        if (!storeRequirementsMarkdown.empty()) {
            y += 12;
            text(50, y, russianUi ? "Требования" : "Requirements", 20, {245, 249, 252, 255}, true);
            y += 32;
            for (const auto &line : storeRequirementsMarkdown) {
                if (y + line.height >= 150 && y < 488)
                    drawMarkdownLine(50, y, line, {220, 231, 240, 235});
                y += line.height;
            }
        }
        if (!storeGalleryPaths.empty()) {
            y += 16;
            SDL_Rect galleryClip{50, 150, 860, 338};
            SDL_RenderSetClipRect(renderer, &galleryClip);
            for (size_t i = 0; i < storeGalleryPaths.size(); ++i) {
                int x = 50 + (int)i * galleryStep - storeGalleryScroll;
                if (x + galleryW <= 50 || x >= 910)
                    continue;
                const auto &path = storeGalleryPaths[i];
                auto found = storeGalleryTextures.find(path);
                if (found == storeGalleryTextures.end() && y + galleryH >= 150 && y < 488) {
                    storeIconLoader.request(storeGalleryUrls[i], path, release.id, galleryW,
                                            galleryH, 9);
                }
                roundRect(x, y, galleryW, galleryH, 9, {18, 36, 53, 255});
                if (found != storeGalleryTextures.end()) {
                    SDL_Rect dst{x, y, galleryW, galleryH};
                    SDL_RenderCopy(renderer, found->second, nullptr, &dst);
                }
            }
        }
        SDL_RenderSetClipRect(renderer, nullptr);
        if (!storeFooterFadeTexture)
            storeFooterFadeTexture = createStoreFooterFadeTexture();
        if (storeFooterFadeTexture) {
            SDL_Rect fade{0, screenHeight - storeFooterFadeH, screenWidth, storeFooterFadeH};
            SDL_RenderCopy(renderer, storeFooterFadeTexture, nullptr, &fade);
        }
        auto footer = storeFooterLayout();
        if (footer.download >= 0) {
            bool activeDownload = storeDownloadState() == 1;
            buttonIcon(1, footer.download, 501, 18, 210);
            text(footer.download + 25, 501,
                 tr(activeDownload ? "Pause download" : "Resume download"), 15,
                 {230, 238, 244, 220});
        }
        if (footer.cancel >= 0) {
            buttonIcon(5, footer.cancel, 501, 18, 210);
            text(footer.cancel + 25, 501, tr("Cancel"), 15, {230, 238, 244, 220});
        }
        if (footer.install >= 0) {
            buttonIcon(0, footer.install, 501, 18, 210);
            text(footer.install + 25, 501, action, 15,
                 {230, 238, 244, 220});
        }
        if (footer.gallery >= 0) {
            buttonIcon(2, footer.gallery, 501, 18, 210);
            buttonIcon(3, footer.gallery + 24, 501, 18, 210);
            text(footer.gallery + 50, 501, russianUi ? "Скриншоты" : "Screenshots", 15,
                 {230, 238, 244, 220});
        }
        buttonIcon(4, footer.back, 501, 18, 210);
        text(footer.back + 25, 501, russianUi ? "Назад" : "Back", 15, {230, 238, 244, 220});
        footerRight = footer.back + 25 + textWidth(russianUi ? "Назад" : "Back", 15);
    } else if (storeOpen) {
        text(50, 26, "Horizon Store", 23, {245, 249, 252, 255}, true);
        roundRect(300, 22, 360, 36, 18, {0, 0, 0, 105});
        if (!searchIconTexture)
            searchIconTexture = createSearchIcon();
        if (searchIconTexture) {
            SDL_SetTextureColorMod(searchIconTexture, storeSearch.empty() ? 195 : 235,
                                   storeSearch.empty() ? 210 : 242,
                                   storeSearch.empty() ? 222 : 250);
            SDL_SetTextureAlphaMod(searchIconTexture, storeSearch.empty() ? 180 : 235);
            SDL_Rect searchIconDst{309, 28, 24, 24};
            SDL_RenderCopy(renderer, searchIconTexture, nullptr, &searchIconDst);
        }
        std::string searchLabel =
            storeSearch.empty()
                ? (russianUi ? "Поиск по названию и описанию" : "Search by title or description")
                : storeSearch;
        int searchWidth = 360 - 52;
        std::string visibleSearch = fitTextToWidth(searchLabel, 12, searchWidth);
        text(340, 32, visibleSearch, 12,
             storeSearch.empty() ? SDL_Color{195, 210, 222, 180} : SDL_Color{238, 244, 249, 245});
        if (storeSearchFocused && !storeSearch.empty() && (SDL_GetTicks() / 500) % 2 == 0) {
            int cx = 340 + textWidth(visibleSearch, 12) + 3;
            rect(cx, 31, 1, 18, {235, 242, 248, 210});
        }
        drawStatus(deviceStatus, !screenDimmed);
        SDL_Rect filterClip{storeListX, storeFilterY, storeListRight - storeListX, storeFilterH};
        SDL_RenderSetClipRect(renderer, &filterClip);
        int categoryX = storeListX - (int)storeCategoryScroll;
        for (size_t c = 0; c < storeCategories.size(); ++c) {
            std::string label = storeCategoryLabel(storeCategories[c], russianUi);
            int width = textWidth(label, 13) + 27;
            if (categoryX + width >= storeListX && categoryX <= storeListRight) {
                if ((int)c == storeCategorySelected)
                    roundRect(categoryX, storeFilterY + 1, width, 28, 14, {255, 255, 255, 43});
                text(categoryX + 14, storeFilterY + 6, label, 13,
                     {233, 240, 246, (Uint8)((int)c == storeCategorySelected ? 250 : 175)},
                     (int)c == storeCategorySelected);
            }
            categoryX += width;
        }
        SDL_RenderSetClipRect(renderer, nullptr);
        buttonIcon(2, storeListX - 24, storeFilterY + 6, 18, 120);
        buttonIcon(3, storeListRight + 6, storeFilterY + 6, 18, 120);
        if (storeFiltered.empty()) {
            std::string emptyLabel =
                storeReleases.empty()
                    ? (storeCatalogSync.isDone()
                           ? (russianUi ? "Каталог недоступен" : "Catalog unavailable")
                           : (russianUi ? "Загрузка каталога…" : "Loading catalog…"))
                    : (russianUi ? "Ничего не найдено" : "No results found");
            text(storeListX, storeListY + 18, emptyLabel, 17, {215, 227, 237, 220});
        }
        int totalCardRows = ((int)storeFiltered.size() + storeGridColumns - 1) / storeGridColumns;
        int firstCardRow = std::max(0, (int)(storeScrollY / storeCardStepY) - 1);
        int lastCardRow =
            std::min(totalCardRows, (int)((storeScrollY + storeListViewH) / storeCardStepY) + 2);
        int keepFirstRow = std::max(0, firstCardRow - 2),
            keepLastRow = std::min(totalCardRows, lastCardRow + 2);
        for (auto it = storeResidentCards.begin(); it != storeResidentCards.end();) {
            size_t index = *it;
            int row = index < storeReleaseRows.size() ? storeReleaseRows[index] : -1;
            if (row < keepFirstRow || row >= keepLastRow) {
                if (index < storeCardTextures.size() && storeCardTextures[index]) {
                    SDL_DestroyTexture(storeCardTextures[index]);
                    storeCardTextures[index] = nullptr;
                    storeCardRequested[index] = false;
                }
                if (index < storeTitleIcons.size() && storeTitleIcons[index]) {
                    SDL_DestroyTexture(storeTitleIcons[index]);
                    storeTitleIcons[index] = nullptr;
                    storeTitleIconRequested[index] = false;
                }
                it = storeResidentCards.erase(it);
            } else
                ++it;
        }
        std::vector<std::string> selectedCardJobs, visibleCardJobs, selectedIconJobs,
            visibleIconJobs, prefetchJobs;
        auto requestStoreCard = [&](size_t filteredIndex, bool prefetch) {
            if (filteredIndex >= storeFiltered.size())
                return;
            size_t releaseIndex = storeFiltered[filteredIndex];
            if (releaseIndex >= storeCardTextures.size())
                return;
            const StoreRelease &release = storeReleases[releaseIndex];
            std::string imageUrl = storeCardImageUrl(release);
            if (!imageUrl.empty()) {
                std::string path = storeImageCachePath(storeAssetDir, release, imageUrl);
                if (!storeCardTextures[releaseIndex]) {
                    storeIconLoader.request(imageUrl, path, release.id);
                    storeCardRequested[releaseIndex] = true;
                    if (prefetch)
                        prefetchJobs.push_back(path);
                    else if ((int)filteredIndex == storeSelection)
                        selectedCardJobs.push_back(path);
                    else
                        visibleCardJobs.push_back(path);
                }
            }
            if (!release.icon.empty() && !storeTitleIcons[releaseIndex]) {
                std::string path = storeIconCachePath(storeAssetDir, release);
                storeIconLoader.request(release.icon, path, release.id, storeTitleIconSize,
                                        storeTitleIconSize, 4);
                storeTitleIconRequested[releaseIndex] = true;
                if (prefetch)
                    prefetchJobs.push_back(path);
                else if ((int)filteredIndex == storeSelection)
                    selectedIconJobs.push_back(path);
                else
                    visibleIconJobs.push_back(path);
            }
        };
        for (int row = firstCardRow; row < lastCardRow; ++row)
            for (int col = 0; col < storeGridColumns; ++col) {
                int index = row * storeGridColumns + col;
                int y = storeListY + storeGridPadY + row * storeCardStepY - (int)storeScrollY;
                if (index < (int)storeFiltered.size() &&
                    y + storeCardH >= storeListY + storeGridPadY - 3 && y <= screenHeight)
                    requestStoreCard((size_t)index, false);
            }
        int prefetchRow = lastCardRow;
        for (int col = 0; col < storeGridColumns; ++col) {
            int index = prefetchRow * storeGridColumns + col;
            if (index < (int)storeFiltered.size())
                requestStoreCard((size_t)index, true);
        }
        std::vector<std::string> priorityJobs;
        priorityJobs.reserve(selectedCardJobs.size() + visibleCardJobs.size() +
                             selectedIconJobs.size() + visibleIconJobs.size() +
                             prefetchJobs.size());
        priorityJobs.insert(priorityJobs.end(), selectedCardJobs.begin(), selectedCardJobs.end());
        priorityJobs.insert(priorityJobs.end(), visibleCardJobs.begin(), visibleCardJobs.end());
        priorityJobs.insert(priorityJobs.end(), selectedIconJobs.begin(), selectedIconJobs.end());
        priorityJobs.insert(priorityJobs.end(), visibleIconJobs.begin(), visibleIconJobs.end());
        priorityJobs.insert(priorityJobs.end(), prefetchJobs.begin(), prefetchJobs.end());
        storeIconLoader.prioritize(priorityJobs);
        SDL_Rect storeListClip{0, storeListY + storeGridPadY - 3, screenWidth,
                               screenHeight - storeListY - storeGridPadY + 3};
        SDL_RenderSetClipRect(renderer, &storeListClip);
        for (int row = firstCardRow; row < lastCardRow; ++row)
            for (int col = 0; col < storeGridColumns; ++col) {
                int i = row * storeGridColumns + col;
                if (i < 0 || i >= (int)storeFiltered.size())
                    continue;
                size_t releaseIndex = storeFiltered[(size_t)i];
                const StoreRelease &release = storeReleases[releaseIndex];
                int x = storeListX + storeGridPadX + col * storeCardStepX,
                    y = storeListY + storeGridPadY + row * storeCardStepY - (int)storeScrollY;
                if (y + storeCardH < storeListY + storeGridPadY - 3 || y > screenHeight)
                    continue;
                bool active = i == storeSelection;
                SDL_Rect card{x, y, storeCardW, storeCardH};
                if (active)
                    roundRect(x - 3, y - 3, storeCardW + 6, storeCardH + 6, 9, {48, 104, 255, 245});
                roundRect(x, y, storeCardW, storeCardH, 9, {11, 19, 28, 255});
                SDL_Texture *texture = storeCardTextures[releaseIndex];
                if (texture)
                    SDL_RenderCopy(renderer, texture, nullptr, &card);
                else {
                    roundRect(x, y, storeCardW, storeCardH, 9, {27, 49, 67, 255});
                    std::string mark = release.title.empty() ? "?" : release.title.substr(0, 1);
                    text(x + 14, y + 12, mark, 30, {224, 237, 247, 170}, true);
                }
                if (!storeFadeTexture)
                    storeFadeTexture = createStoreFadeTexture();
                if (storeFadeTexture) {
                    SDL_Rect fadeDst{x, y + storeCardH - storeCardFadeH, storeCardW,
                                     storeCardFadeH};
                    SDL_RenderCopy(renderer, storeFadeTexture, nullptr, &fadeDst);
                }
                bool installed = !release.id.empty() && storeInstalledIds.count(release.id) != 0 &&
                                 !updates.isIncomplete(release.id);
                std::string jobId = UpdateService::storeJobId(release.id);
                bool installing = frameUpdate.id == jobId &&
                                  (frameUpdate.phase == 2 || frameUpdate.phase == 5);
                std::string tagLabel;
                if (installing)
                    tagLabel = russianUi ? "Идёт установка" : "Installing";
                else if (installed)
                    tagLabel = tr("Installed");
                else if (release.sizeBytes || release.gameFilesBytes) {
                    uint64_t totalBytes = release.sizeBytes > UINT64_MAX - release.gameFilesBytes
                                              ? UINT64_MAX
                                              : release.sizeBytes + release.gameFilesBytes;
                    tagLabel = formatStoreSize(totalBytes);
                }
                if (!tagLabel.empty()) {
                    int tagWidth = textWidth(tagLabel, 11) + 18;
                    int tagX = x + storeCardW - tagWidth - 8;
                    roundRect(tagX, y + 8, tagWidth, 22, 7,
                              installed && !installing ? SDL_Color{48, 104, 255, 220}
                                                       : SDL_Color{0, 0, 0, 170});
                    text(tagX + (tagWidth - textWidth(tagLabel, 11)) / 2, y + 12, tagLabel, 11,
                         {242, 247, 251, 245}, true);
                }
                const auto &titleLines = storeTitleCache.get(releaseIndex, release.title);
                int titleY = y + storeCardH - 50 - ((int)titleLines.size() - 1) * 20;
                if (storeTitleIcons[releaseIndex]) {
                    SDL_Rect iconDst{x + 10, titleY - 53, storeTitleIconSize, storeTitleIconSize};
                    SDL_RenderCopy(renderer, storeTitleIcons[releaseIndex], nullptr, &iconDst);
                }
                for (size_t line = 0; line < titleLines.size(); ++line)
                    text(x + 10, titleY + (int)line * 20, titleLines[line], 18,
                         {250, 252, 255, 255}, true);
                int infoX = x + 10, infoWidth = storeCardW - 20;
                if (!release.description.empty() && infoWidth > 0) {
                    auto it = storeShortMarkdown.find(releaseIndex);
                    if (it == storeShortMarkdown.end())
                        it = storeShortMarkdown
                                 .emplace(releaseIndex,
                                          markdownLayout(release.description, 12, infoWidth))
                                 .first;
                    if (!it->second.empty())
                        drawMarkdownLine(infoX, y + storeCardH - 24, it->second.front(),
                                         {219, 229, 238, 235});
                }
            }
        SDL_RenderSetClipRect(renderer, nullptr);
        if (!storeFooterFadeTexture)
            storeFooterFadeTexture = createStoreFooterFadeTexture();
        if (storeFooterFadeTexture) {
            SDL_Rect fade{0, screenHeight - storeFooterFadeH, screenWidth, storeFooterFadeH};
            SDL_RenderCopy(renderer, storeFooterFadeTexture, nullptr, &fade);
        }
        int footerX = 50;
        auto storePrompt = [&](int icon, const std::string &label) {
            buttonIcon(icon, footerX, 501, 18, 210);
            text(footerX + 25, 501, label, 15, {230, 238, 244, 220});
            footerRight = footerX + 25 + textWidth(label, 15);
            footerX += 25 + textWidth(label, 15) + 30;
        };
        if (!storeFiltered.empty())
            storePrompt(0, russianUi ? "Подробнее" : "Details");
        storePrompt(4, russianUi ? "Назад" : "Back");
        storePrompt(1, russianUi ? "Поиск" : "Search");
    } else if (settingsOpen) {
        const char *settingsTitle = "Settings";
        if (settingsPage > 0)
            settingsTitle = settingsGroups[settingsPage - 1].name;
        if (appListOpen)
            settingsTitle = "All applications";
        else if (transferOpen)
            settingsTitle = "Browser transfer";
        text(50, 26, tr(settingsTitle), 22, {245, 249, 252, 255}, true);
        drawStatus(deviceStatus, !screenDimmed);
    } else {
        if (profileIcon) {
            SDL_Rect profileDst{50, 23, 36, 36};
            SDL_RenderCopy(renderer, profileIcon, nullptr, &profileDst);
        } else {
            roundRect(50, 23, 36, 36, 18, {190, 198, 207, 235});
            roundRect(64, 30, 8, 8, 4, {105, 116, 129, 245});
            roundRect(58, 42, 20, 12, 6, {105, 116, 129, 245});
        }
        text(96, 22, HORIZON_APP_NAME, 16, {245, 249, 252, 245}, true);
        const std::string ftpProfileLine =
            ftp.running && !ftp.boundIp.empty() ? ftp.boundIp : tr("FTP inactive");
        text(96, 44, ftpProfileLine, 11, {220, 232, 242, 190});
        drawStatus(deviceStatus, !screenDimmed);
    }

    auto prompt = [&](int icon, int x, const std::string &label, Uint8 alpha = 220) {
        const int y = 501, size = 18, fontSize = 15;
        buttonIcon(icon, x, y, size, alpha);
        int labelY = y + size / 2 - (int)std::round(32.f * fontSize / 58.f);
        text(x + 25, labelY, label, fontSize, {230, 238, 244, alpha});
        footerRight = std::max(footerRight, x + 25 + textWidth(label, fontSize));
    };

    if (!settingsOpen && !storeOpen && !downloadsOpen) {
        auto tabCategories = availableCategories();
        buttonIcon(2, tabStartX - 26, tabY + (tabH - 18) / 2, 18, 120);
        int tabsRight = tabStartX;
        for (int i : tabCategories) {
            int x = tabsRight, width = tabWidth(i);
            bool active = i == category;
            if (active)
                roundRect(x, tabY, width, tabH, tabH / 2, {211, 228, 239, 58});
            int labelY = tabY + tabH / 2 - (int)std::round(32.f * tabFont / 58.f);
            text(x + (width - textWidth(tabNames[i], tabFont)) / 2, labelY, tabNames[i], tabFont,
                 {244, 249, 252, (Uint8)(active ? 255 : 190)}, active);
            tabsRight += width + tabGap;
        }
        buttonIcon(3, tabsRight - tabGap + 8, tabY + (tabH - 18) / 2, 18, 120);

        for (int j = firstVis; j < lastVis; j++) {
            int index = visible[j];
            if (!coverAtlas.has(index) && !iconChecked[index]) {
                iconChecked[index] = true;
                if (coverAsync) {
                    coverLoader.request(index, apps[index], false);
                } else {
                    if (SDL_Surface *s = decodeCoverSurface(apps[index])) {
                        coverAtlas.insert(index, s, visible, firstVis, lastVis);
                        SDL_FreeSurface(s);
                    }
                }
            }
            SDL_Texture *tex = nullptr;
            const SDL_Rect *srcRect = nullptr;
            if (coverAtlas.has(index)) {
                const auto &slot = coverAtlas.appSlots[index];
                tex = coverAtlas.pages[slot.page];
                srcRect = &slot.src;
            }
            int side = cardSides[j];
            int x = cardX - 4 + cardPositions[j] - (int)scroll + (j == selected ? 4 : 0);
            if (x + side >= 0 && x <= screenWidth) {
                cover(apps[index], x, cardY + (cardSize - side) / 2, side, j == selected, tex,
                      srcRect);
                if (hiddenApps.count(apps[index].id))
                    roundRect(x, cardY + (cardSize - side) / 2, side, side, 4, {0, 0, 0, 150});
                const UpdateProgress &iconProgress = frameUpdate;
                if (iconProgress.id == apps[index].id &&
                    (iconProgress.phase == 1 || iconProgress.phase == 2 ||
                     iconProgress.phase == 5)) {
                    int y = cardY + (cardSize - side) / 2, barX = x + 10, barY = y + side - 16,
                        barW = side - 20;
                    roundRect(barX, barY, barW, 6, 3, {4, 10, 18, 190});
                    if (iconProgress.phase == 1 && iconProgress.total) {
                        float ratio = std::max(0.f, std::min(1.f, (float)iconProgress.received /
                                                                      (float)iconProgress.total));
                        int fill = (int)std::round(barW * ratio);
                        if (fill > 0)
                            roundRect(barX, barY, fill, 6, 3, {65, 145, 255, 255});
                    } else {
                        int fill = std::min(38, barW), travel = barW - fill;
                        if (travel > 0) {
                            int offset = (int)((SDL_GetTicks() / 8u) % (Uint32)(travel * 2));
                            if (offset > travel)
                                offset = travel * 2 - offset;
                            roundRect(barX + offset, barY, fill, 6, 3, {65, 145, 255, 255});
                        }
                    }
                }
            }
        }

        if (current >= 0) {
            App &a = apps[current];
            text(50, 339, displayAppTitle(a), 34);
            const UpdateProgress &updateState = frameUpdate;
            bool updatingThis =
                updateState.id == a.id &&
                (updateState.phase == 1 || updateState.phase == 2 || updateState.phase == 5);
            std::string releaseTag;
            const std::string &installedVersion = a.isVpk ? a.packageVersion : a.version;
            const bool latestVersionKnown =
                !a.latestVersion.empty() && !isPlaceholderVersion(a.latestVersion);
            if (updatingThis && updateState.phase == 1) {
                if (updateState.total) {
                    auto shortSize = [](uint64_t n) {
                        char b[24];
                        if (n >= 1024 * 1024)
                            snprintf(b, sizeof b, "%.1f MB", n / (1024.f * 1024.f));
                        else
                            snprintf(b, sizeof b, "%.0f KB", n / 1024.f);
                        return std::string(b);
                    };
                    std::string got = shortSize(updateState.received),
                                all = shortSize(updateState.total);
                    releaseTag = got + " / " + all;
                } else
                    releaseTag = tr("Downloading");
            } else if (updatingThis && (updateState.phase == 2 || updateState.phase == 5))
                releaseTag = updateState.packageInstall ? tr("Installing") : tr("Updating");
            else if (updates.isQueued(a.id))
                releaseTag = tr("Queued");
            else if (!installedVersion.empty()) {
                if (!isPlaceholderVersion(installedVersion)) {
                    if (hasAvailableUpdate(a))
                        releaseTag = russianUi ? "Доступно обновление" : "Update available";
                    else
                        releaseTag = normalizeVersionTag(installedVersion);
                }
            } else if (latestVersionKnown)
                releaseTag = normalizeVersionTag(a.latestVersion);
            if (a.isVpk)
                releaseTag = "VPK";
            if (hiddenApps.count(a.id) && !updatingThis && !updates.isQueued(a.id))
                releaseTag = tr("Hidden");
            if (updates.isManuallyPaused(a.id))
                releaseTag = tr("Download paused");
            if (!releaseTag.empty()) {
                int tagWidth = textWidth(releaseTag, 13) + 14,
                    tagX = 50 + textWidth(displayAppTitle(a), 34) + 14;
                int titleBoxHeight = 34 * 80 / 58,
                    tagY = 339 + (int)std::round((titleBoxHeight - 23) / 2.f) - 3;
                if (tagX + tagWidth < screenWidth - 35) {
                    roundRect(tagX, tagY, tagWidth, 23, 10, {0, 0, 0, 178});
                    text(tagX + 7, tagY + 4, releaseTag, 13, {226, 236, 244, 180}, true);
                }
            }
            if (settings.values[3])
                wrappedAppDescription(51, 388, a, 15, screenWidth - 102, 2, {208, 222, 232, 220});
            if (!a.isVpk && appCategory(a) != 5) {
                TrophyInfo trophy = trophyLoader.get(a);
                uint64_t seconds = 0;
                auto pt = playTimes.find(a.id);
                if (pt != playTimes.end())
                    seconds = pt->second;
                const int tagY = 438, tagH = 29;
                int tagX = 50;
                if (trophy.total > 0 && trophy.unlocked > 0) {
                    char count[32];
                    std::snprintf(count, sizeof(count), "%d / %d", trophy.unlocked, trophy.total);
                    std::string label = count;
                    if (!trophy.lastName.empty())
                        label += "  " + trophy.lastName;
                    int maxWidth = seconds ? 520 : screenWidth - 100;
                    label = fitTextToWidth(label, 13, maxWidth);
                    int tagW = 8 + 17 + 6 + textWidth(label, 13) + 8;
                    roundRect(tagX, tagY, tagW, tagH, 5, {0, 0, 0, 96});
                    if (!trophyTagTexture)
                        trophyTagTexture = createTagIcon(true);
                    if (trophyTagTexture) {
                        SDL_Rect icon{tagX + 8, tagY + 6, 17, 17};
                        SDL_RenderCopy(renderer, trophyTagTexture, nullptr, &icon);
                    }
                    text(tagX + 31, tagY + 7, label, 13, {225, 236, 244, 235});
                    tagX += tagW + 8;
                }
                if (seconds) {
                    std::string label = formatPlaytime(seconds);
                    int tagW = 8 + 17 + 6 + textWidth(label, 13) + 8;
                    roundRect(tagX, tagY, tagW, tagH, 5, {0, 0, 0, 96});
                    if (!clockTagTexture)
                        clockTagTexture = createTagIcon(false);
                    if (clockTagTexture) {
                        SDL_Rect icon{tagX + 8, tagY + 6, 17, 17};
                        SDL_RenderCopy(renderer, clockTagTexture, nullptr, &icon);
                    }
                    text(tagX + 31, tagY + 7, label, 13, {225, 236, 244, 235});
                }
            }
        } else {
            if (libScanning) {
                text(50, 350, "SCANNING APPLICATIONS...", 20, {221, 234, 243, 240});
                text(50, 380, "PLEASE WAIT", 13, {181, 201, 215, 200});
            } else {
                text(50, 350, "NO APPLICATIONS FOUND", 20, {221, 234, 243, 240});
                text(50, 380, "TRY ANOTHER CATEGORY", 13, {181, 201, 215, 200});
            }
        }

        const UpdateProgress &footerUpdate = frameUpdate;
        bool updatingSelected =
            current >= 0 && footerUpdate.id == apps[current].id &&
            (footerUpdate.phase == 1 || footerUpdate.phase == 2 || footerUpdate.phase == 5);
        bool queuedSelected = current >= 0 && updates.isQueued(apps[current].id);
        bool pausedSelected = current >= 0 && updates.isManuallyPaused(apps[current].id);
        auto footer = footerPositions(current, &frameUpdate);
        int actionX = footer[0], moveX = footer[1], categoryX = footer[2];
        if (updatingSelected) {
            Uint32 phase = SDL_GetTicks() / 90;
            for (int i = 0; i < 8; i++) {
                float a0 = (float)(i * 0.785398163);
                int cx = 59 + (int)std::round(std::cos(a0) * 7),
                    cy = 510 + (int)std::round(std::sin(a0) * 7);
                Uint8 alpha = (Uint8)(70 + ((i + (int)phase) % 8) * 23);
                roundRect(cx - 2, cy - 2, 4, 4, 2, {235, 244, 250, alpha});
            }
            if (footerUpdate.phase == 1)
                text(78, 502, downloadFooterLabel(footerUpdate), 15, {230, 238, 244, 220});
            else if (footerUpdate.phase == 2 || footerUpdate.phase == 5)
                text(78, 502,
                     footerUpdate.packageInstall
                         ? (russianUi ? "Идёт установка..." : "Installing...")
                         : (russianUi ? "Идёт обновление..." : "Updating..."),
                     15, {230, 238, 244, 220});
            if (footerUpdate.phase == 1)
                prompt(1, downloadPauseX(footerUpdate), tr("Pause download"));
        } else if (pausedSelected) {
            prompt(1, 50, tr("Resume download"));
        } else {
            bool installationBusy = footerUpdate.phase == 2;
            bool queuedAction =
                current >= 0 && updates.isQueued(apps[current].id) && !updatingSelected;
            if (current < 0 || !apps[current].isVpk)
                prompt(0, 50,
                       tr(current >= 0 && updates.isIncomplete(apps[current].id) ? "Install" : "Open"),
                       installationBusy ? 95 : 220);
            if (actionX >= 0)
                prompt(1, actionX,
                       apps[current].isVpk
                           ? (queuedAction ? tr("Installation queued") : tr("Install"))
                           : (queuedAction
                                  ? tr("Update queued")
                                  : (updates.hasDownloadedUpdate(apps[current]) ? tr("Install")
                                                                                   : tr("Update"))),
                       queuedAction ? 100 : 220);
            prompt(6, moveX, "Move");
            prompt(5, categoryX, "Configure");
        }
        const int cancelX = cancelPromptX(current, frameUpdate);
        if (cancelX >= 0)
            prompt(4, cancelX, tr("Cancel"));
        if (configureOpen) {
            rect(0, 0, screenWidth, screenHeight, {0, 0, 0, 170});
            const int infoY = configureRowsY + (int)configureItems.size() * configureRowStep + 10;
            roundRect(270, 82, 420, infoY + 68 - 82, 10, {15, 25, 34, 248});
            text(290, 96, tr("Configure"), 20);
            for (int i = 0; i < (int)configureItems.size(); ++i) {
                const int y = configureRowsY + i * configureRowStep;
                const ConfigureItem item = configureItems[i];
                if (configureChoice == i)
                    roundRect(280, y, 400, 40, 6, {0, 0, 0, 130});
                text(290, y + 8,
                     tr(item == ConfigureItem::category ? "Change category"
                        : item == ConfigureItem::rename ? "Rename"
                        : item == ConfigureItem::hide
                            ? (hiddenApps.count(configureId) ? "Show application"
                                                             : "Hide application")
                            : "Delete application"),
                     17);
            }
            std::string sizeLabel = configureSize && configureSize->done.load()
                                        ? formatStoreSize(configureSize->bytes) : "...";
            std::string dateLabel = "—";
            auto history = launchHistory.find(configureId);
            if (history != launchHistory.end() && history->second.timestamp > 0) {
                time_t stamp = (time_t)history->second.timestamp;
                if (auto *date = std::localtime(&stamp)) {
                    char value[16];
                    std::strftime(value, sizeof value, "%Y-%m-%d", date);
                    dateLabel = formatStoreDate(value, russianUi);
                }
            }
            text(290, infoY, tr("Size") + ": " + sizeLabel, 15, {205, 220, 230, 220});
            text(290, infoY + 29, tr("Last launch") + ": " + dateLabel, 15, {205, 220, 230, 220});
        }
        if (renameOpen) {
            rect(0, 0, screenWidth, screenHeight, {0, 0, 0, 170});
            roundRect(270, 170, 420, 180, 10, {15, 25, 34, 248});
            text(290, 190, tr("Rename"), 20);
            text(290, 245, fitTextToWidth(renameDraft, 17, 380), 17);
        }
        if (categoryPicker) {
            rect(0, 0, screenWidth, screenHeight, {0, 0, 0, 170});
            roundRect(270, 112, 420, 322, 10, {15, 25, 34, 248});
            text(290, 128, tr("Choose category"), 20);
            for (int i = 0; i < tabCount; i++) {
                int y = 170 + i * 40;
                if (i == categoryChoice)
                    roundRect(280, y, 400, 36, 6, {0, 0, 0, 130});
                text(290, y + 6, i == 0 ? tr("Automatic") : tabNames[i], 17, {245, 249, 252, 255});
            }
        }
    }

    if (settingsOpen && !downloadsOpen) {
        if (appListOpen) {
            uint64_t total = 0;
            bool measured = true;
            for (const AppListRow &row : appList) {
                total += row.bytes;
                measured = measured && row.measured;
            }
            std::string summary = (russianUi ? "Приложений: " : "Applications: ") +
                                  std::to_string(appList.size()) +
                                  (russianUi ? " · Занимают: " : " · Used: ") +
                                  (measured ? formatStoreSize(total) : "...");
            if (storageInfo.valid)
                summary += (russianUi ? " · Свободно: " : " · Free: ") +
                           formatStoreSize(storageInfo.freeBytes);
            text(50, 92, summary, 15, {205, 220, 230, 220});
            const int last = std::min((int)appList.size(), appListFirst + appListRows);
            for (int i = appListFirst; i < last; ++i) {
                const AppListRow &row = appList[i];
                const int y = appListTop + (i - appListFirst) * appListStep;
                if (i == appListChoice)
                    roundRect(50, y, 860, 56, 7, {0, 0, 0, 105});
                rowIcon({60, y + 7, 42, 42}, row.id, row.title);
                const std::string size = uninstaller.running() && uninstaller.id == row.id
                                             ? tr("Deleting...")
                                         : !row.measured ? "..."
                                         : row.bytes     ? formatStoreSize(row.bytes)
                                                         : "—";
                text(116, y + 6, fitTextToWidth(row.title, 18, 730 - textWidth(size, 16)), 18);
                text(116, y + 33, row.date.empty() ? "—" : row.date, 12, {205, 220, 230, 180});
                text(896 - textWidth(size, 16), y + 16, size, 16, {205, 224, 240, 230});
            }
            // Полоса справа показывает место в длинном списке.
            if ((int)appList.size() > appListRows) {
                const int height = appListRows * appListStep - 4, count = (int)appList.size();
                const int thumb = std::max(24, height * appListRows / count);
                roundRect(916, appListTop + (height - thumb) * appListFirst / (count - appListRows), 4,
                          thumb, 2, {205, 224, 240, 110});
            }
            int backX = 50;
            if (appListCanDelete()) {
                prompt(5, 50, "Delete application");
                backX += 25 + textWidth("Delete application", 15) + 34;
            }
            prompt(4, backX, "Back");
        } else if (transferOpen) {
            if (webTransfer.running) {
                constexpr int dot = 10, quiet = 4 * dot, qrX = 50, qrY = 92,
                              qrSide = QrCode::size * dot + 2 * quiet, rightX = qrX + qrSide + 36,
                              rightW = 910 - rightX;
                // В коде указан IP: он откроется и там, где имена .local не работают.
                const std::string number = webTransfer.address(webTransfer.ip);
                const std::string name = localName.name();
                static std::string drawnLink;
                static QrCode qr;
                if (number != drawnLink) {
                    qr = QrCode(number);
                    drawnLink = number;
                }
                if (qr.valid) {
                    roundRect(qrX, qrY, qrSide, qrSide, 10, {255, 255, 255, 255});
                    for (int y = 0; y < QrCode::size; ++y)
                        for (int x = 0, end; x < QrCode::size; x = end) {
                            for (end = x + 1; end < QrCode::size && qr.dark[y][end] == qr.dark[y][x];)
                                ++end;
                            if (qr.dark[y][x])
                                rect(qrX + quiet + x * dot, qrY + quiet + y * dot, (end - x) * dot, dot,
                                     {0, 0, 0, 255});
                        }
                }
                const SDL_Color plain{230, 238, 244, 240}, soft{205, 220, 230, 200};
                wrappedText(rightX, 104, "1. Connect your phone or computer to the same Wi-Fi network.", 17,
                            rightW, 2, plain);
                wrappedText(rightX, 172, "2. Scan the QR code or open this address in a browser:", 17,
                            rightW, 2, plain);
                text(rightX, 228, name.empty() ? number : webTransfer.address(name), 24,
                     {245, 249, 252, 255}, true);
                if (!name.empty())
                    text(rightX, 264, (russianUi ? "или " : "or ") + number, 15, soft);
                wrappedText(rightX, 308, "3. Choose VPK files. They will appear in the library.", 17, rightW,
                            2, plain);
                wrappedText(rightX, 376, "You can leave this screen while the page is open in the browser.", 14,
                            rightW, 2, soft);
            } else
                text(50, 112, tr(deviceStatus.network == 1 ? "Starting..." : "Connect to Wi-Fi"), 20);
            prompt(4, 50, "Back");
        } else if (aboutOpen) {
            text(50, 151, "Horizon", 34);
            wrappedText(
                50, 216,
                "A launcher for PS Vita games and homebrew. Open Sans font. Catalogs: VitaDB, Wikidata and PSVitaAlive. FTP: libftpvita by xerpi.",
                17, screenWidth - 100, 5, {220, 232, 242, 230});
            prompt(4, 50, "Back");
        } else {
            if (settingsPage == 0) {
                for (int i = 0; i < settingsGroupCount; i++) {
                    int y = settingsTop + i * 48;
                    if (i == settingsChoice)
                        roundRect(34, y, 892, 42, 7, {0, 0, 0, 105});
                    text(50, y + 8, tr(settingsGroups[i].name), 19);
                }
                prompt(0, 50, "Select");
                int closeX = 50 + 25 + textWidth("Select", 15) + 34;
                prompt(4, closeX, "Close");
            } else {
                const SettingGroup &group = settingsGroups[settingsPage - 1];
                // Текст занимает всю ширину контента, подсветка выступает за него на 16 точек.
                for (int i = 0; i < group.count; i++) {
                    int y = settingsTop + i * 58, row = group.rows[i];
                    if (i == settingsChoice)
                        roundRect(34, y, 892, 48, 7, {0, 0, 0, 105});
                    text(50, y + 10, settingName(row), 18);
                    std::string value = row == 24 ? formatSystemStorageLabel(storageInfo)
                                        : row == 21 ? selfUpdateLabel()
                                        : row == 30 ? tr(pluginCheck.thread && !pluginCheck.done.load() ? "Checking..."
                                                         : pluginCheck.state.load() > PluginSetup::absent
                                                             ? "Installed" : "Not installed")
                                                  : settingValue(settings, row);
                    text(910 - textWidth(value, 16), y + 12, value, 16, {205, 224, 240, 230});
                }
                prompt(6, 50, "Choose / Change");
                int backX = 50 + 25 + textWidth("Choose / Change", 15) + 34;
                prompt(4, backX, "Back");
            }
        }
    }

    auto drawConfirm = [&](const char *title, const std::string &name, const char *note,
                           const std::string &yes, const char *no) {
        rect(0, 0, screenWidth, screenHeight, {0, 0, 0, 170});
        roundRect(245, 165, 470, 210, 14, {18, 29, 40, 255});
        text(270, 186, title, 23, {245, 249, 252, 255}, true);
        text(270, 228, fitTextToWidth(name, 16, 420), 16, {220, 231, 240, 235});
        text(270, 258, note, 15, {190, 207, 220, 220});
        buttonIcon(1, 300, 326, 18);
        text(325, 326, yes, 16, {245, 249, 252, 255});
        buttonIcon(4, 480, 326, 18);
        text(505, 326, no, 16, {245, 249, 252, 255});
    };
    if (uninstallConfirm) {
        auto target = std::find_if(apps.begin(), apps.end(),
                                   [&](const App &app) { return app.id == configureId; });
        drawConfirm(russianUi ? "Удалить приложение?" : "Delete application?",
                    target == apps.end() ? "" : displayAppTitle(*target),
                    russianUi ? "Отменить нельзя. Сохранения могут удалиться."
                              : "Cannot be undone. Saves may be deleted.",
                    russianUi ? "Удалить" : "Delete", russianUi ? "Отмена" : "Cancel");
    }
    if (!cancelConfirmId.empty())
        drawConfirm(russianUi ? "Отменить загрузку?" : "Cancel download?", cancelConfirmTitle,
                    russianUi ? "Скачанная часть будет удалена."
                              : "The downloaded part will be deleted.",
                    tr("Cancel"), russianUi ? "Назад" : "Back");

    if (fullResetConfirm) {
        rect(0, 0, screenWidth, screenHeight, {0, 0, 0, 170});
        roundRect(245, 165, 470, 210, 14, {18, 29, 40, 255});
        text(270, 186, tr("Full reset"), 23, {245, 249, 252, 255}, true);
        text(270, 228, russianUi ? "Удалить данные Horizon и перезапустить?"
                                 : "Delete Horizon data and restart?", 16, {220, 231, 240, 235});
        text(270, 258, russianUi ? "Настройки, кеш и история будут удалены."
                                 : "Settings, cache and history will be deleted.", 15, {190, 207, 220, 220});
        buttonIcon(0, 300, 326, 18);
        text(325, 326, russianUi ? "Удалить" : "Delete", 16, {245, 249, 252, 255});
        buttonIcon(4, 480, 326, 18);
        text(505, 326, russianUi ? "Отмена" : "Cancel", 16, {245, 249, 252, 255});
    }

    if (pluginDialog != PluginDialog::none) {
        const bool offer = pluginDialog == PluginDialog::offer, restart = pluginDialog == PluginDialog::restart;
        rect(0, 0, screenWidth, screenHeight, {0, 0, 0, 170});
        roundRect(225, 110, 510, 260, 14, {18, 29, 40, 255});
        text(250, 130,
             offer     ? tr("Install the Horizon plugins?")
             : restart ? (russianUi ? "Перезагрузить приставку?" : "Restart the console?")
                       : (russianUi ? "Удалить плагины Horizon?" : "Remove the Horizon plugins?"),
             23, {245, 249, 252, 255}, true);
        wrappedText(250, 172,
                    offer     ? pluginOfferText(pluginRival)
                    : restart ? (russianUi ? "Изменения плагинов вступят в силу после перезагрузки. Загрузки продолжатся."
                                           : "Plugin changes take effect after a restart. Downloads will continue.")
                              : (russianUi ? "Меню в игре, возврат в Horizon, загрузки во время игры и запуск при включении перестанут работать."
                                           : "The in-game menu, return to Horizon, downloads while playing and start with the console will stop working."),
                    15, 460, 7, {190, 207, 220, 230});
        buttonIcon(1, 275, 331, 18);
        text(300, 331,
             offer     ? (russianUi ? "Установить" : "Install")
             : restart ? (russianUi ? "Перезагрузить" : "Restart")
                       : (russianUi ? "Удалить" : "Remove"),
             16, {245, 249, 252, 255});
        buttonIcon(4, 500, 331, 18);
        text(525, 331, restart ? (russianUi ? "Позже" : "Later") : tr("Not now"), 16, {245, 249, 252, 255});
    }

    // Уведомление временно занимает место плашки.
    const DownloadPlate plate = SDL_GetTicks() < noticeUntil ? DownloadPlate{} : downloadPlate();
    downloadPlateBox = plate.box;
    if (plate.box.w) {
        const SDL_Rect &box = plate.box;
        roundRect(box.x, box.y, box.w, box.h, 7, {7, 13, 20, 235});
        text(box.x + 12, box.y + 6, plate.label, 13, {230, 238, 244, 240});
        // В ячейке атласа кнопка SELECT занимает всю ширину и половину высоты.
        buttonIcon(7, box.x + box.w - plateKeySize - 8, box.y + (box.h - plateKeySize) / 2,
                   plateKeySize, 220);
    }
    // Все уведомления выводим в правом нижнем углу поверх подсказок.
    if (SDL_GetTicks() < noticeUntil) {
        std::string label = fitTextToWidth(notice, 14, 420);
        int width = textWidth(label, 14) + 24;
        roundRect(910 - width, 496, width, 28, 7, {7, 13, 20, 235});
        text(922 - width, 501, label, 14, {230, 238, 244, 240});
    }
    if (screenDimmed) {
        const Uint8 amounts[] = {100, 160, 205, 230, 242, 255};
        rect(0, 0, screenWidth, screenHeight,
             {0, 0, 0, (Uint8)std::round(amounts[settings.values[6]] * dimProgress)});
    }
    if (idleBlackFading) {
        Uint8 alpha = (Uint8)std::min(255u, (Uint32)(now - idleBlackStarted) * 255u / 1000u);
        rect(0, 0, screenWidth, screenHeight, {0, 0, 0, alpha});
    }
}

if (storeIntroPhase == 3) {
    if (!storeIntroGradient)
        storeIntroGradient = createStoreIntroGradient();
    float t = std::min(1.f, (float)(SDL_GetTicks() - storeRevealStarted) / 180.f);
    Uint8 alpha = (Uint8)std::round(255.f * (1.f - t));
    if (storeIntroGradient) {
        SDL_SetTextureAlphaMod(storeIntroGradient, alpha);
        SDL_Rect full{0, 0, screenWidth, screenHeight};
        SDL_RenderCopy(renderer, storeIntroGradient, nullptr, &full);
        SDL_SetTextureAlphaMod(storeIntroGradient, 255);
    }
    if (storeIntroIcon && alpha) {
        int side = 204;
        SDL_Rect logoDst{(screenWidth - side) / 2, (screenHeight - side) / 2, side, side};
        SDL_SetTextureAlphaMod(storeIntroIcon, alpha);
        SDL_RenderCopy(renderer, storeIntroIcon, nullptr, &logoDst);
        SDL_SetTextureAlphaMod(storeIntroIcon, 255);
    }
}
if (showStats && !screenDimmed) {
    char stats[96];
    snprintf(stats, sizeof stats, "%d fps  idle %u ms  CPU %d  BUS %d  GPU %d  XBAR %d", statsFps,
             (unsigned)(now - lastInput), clocks.armNow, clocks.busNow, clocks.gpuNow,
             clocks.xbarNow);
    text(948 - textWidth(stats, 11), 524, stats, 11, {160, 255, 160, 220});
}
const auto perfRenderEnd = perfTrace.stamp();
lastWork = SDL_GetTicks() - loopStart;
const int64_t frameWorkUs = PerformanceTrace::clockUs() - loopStartUs;
const int64_t frameBudgetUs = settings.fpsLimit ? 16667 : 33333;
if (!shot) {
    // Отсчет от начала прошлого вывода: время самого вывода тоже входит в кадр.
    const int64_t left = frameBudgetUs - (PerformanceTrace::clockUs() - presentStartUs);
    if (left > 0) {
#ifdef __vita__
        sceKernelDelayThread((SceUInt)std::min<int64_t>(left, frameBudgetUs));
#else
        SDL_Delay((Uint32)((std::min(left, frameBudgetUs) + 999) / 1000));
#endif
    }
}
// Передаем готовый кадр SDL. На Vita это также дает системной клавиатуре возможность обновить свой интерфейс.
#ifndef __vita__
if (!menuBackdrop.empty()) {
    // Проверка меню на Mac: рисует тот же код, что и модуль ядра на приставке.
    static std::vector<uint8_t> art;
    static SDL_Surface *game = nullptr;
    static SDL_Texture *screen = nullptr;
    if (!screen) {
        auto app = std::find_if(apps.begin(), apps.end(),
                                [&](const App &value) { return value.id == menuGame; });
        art = GameMenu::build(menuGame, app == apps.end() ? menuGame : displayAppTitle(*app),
                              app == apps.end() ? nullptr : decodeCoverSurface(*app),
                              menuDownload ? std::vector<std::string>{"Need for Speed: Most Wanted"}
                                           : std::vector<std::string>{});
        if (SDL_Surface *loaded = SDL_LoadBMP(menuBackdrop.c_str())) {
            game = SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_ABGR8888, 0);
            SDL_FreeSurface(loaded);
        }
        if (art.empty() || !game) {
            fprintf(stderr, "menu preview: cannot prepare\n");
            resultCode = 2;
            break;
        }
        screen = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING,
                                   game->w, game->h);
    }
    const MenuArt *menu = (const MenuArt *)art.data();
    const time_t clock = time(nullptr);
    const struct tm *local = localtime(&clock);
    // На Mac нет данных о Wi-Fi, поэтому показываем пример сигнала.
    const MenuStatus status{local->tm_hour, local->tm_min, deviceStatus.battery, 3, 0, 85,
                            menuDownload ? 0 : -1, 41, 65};
    MenuPlaces places, panel;
    menuLayout(&places, menu, &status);
    menuPanel(&panel, menu, menuItem);
    std::vector<uint32_t> pixels((size_t)(game->w * game->h));
    for (int y = 0; y < game->h; ++y) {
        uint32_t *row = &pixels[(size_t)(y * game->w)];
        std::memcpy(row, (uint8_t *)game->pixels + y * game->pitch, (size_t)game->w * 4);
        menuDim(row, game->w);
        menuBlendRow(menu, &places, game->w, game->h, y, 0, game->w, row);
        menuBlendRow(menu, &panel, game->w, game->h, y, 0, game->w, row);
    }
    SDL_UpdateTexture(screen, nullptr, pixels.data(), game->w * 4);
    SDL_RenderCopy(renderer, screen, nullptr, nullptr);
}
#endif
const auto perfPresentStart = perfTrace.stamp();
const int64_t previousPresentUs = presentStartUs;
presentStartUs = PerformanceTrace::clockUs();
SDL_RenderPresent(renderer);
const auto perfPresentEnd = perfTrace.stamp();
if (perfPresentStart)
    perfTrace.frame(perfUpdateEnd - perfUpdateStart, perfRenderEnd - perfRenderStart,
                    perfPresentEnd - perfPresentStart);
if (storeOpen && storeKeyboardOpen && SDL_GetTicks() - lastImeFrameHeartbeat >= 1000) {
    startupLog.mark("store.search.frame.presented");
    lastImeFrameHeartbeat = SDL_GetTicks();
}
if (wakeFramePending) {
    char detail[32];
    std::snprintf(detail, sizeof detail, "%u ms", SDL_GetTicks() - wakeInputAt);
    startupLog.mark("dim.wake.frame.presented", detail);
    wakeFramePending = false;
}
if (!firstUiPresentLogged) {
    startupLog.mark("ui.first_frame.presented");
    traceAppTransition("ui.first_frame.presented");
    firstUiPresentLogged = true;
    // Даем интерфейсу прогреться перед фоновыми сетевыми проверками.
    networkChecksNotBefore = SDL_GetTicks() + 12000u;
    downloadsRestoreNotBefore = SDL_GetTicks() + 1000u;
}
{
    Uint32 done = SDL_GetTicks();
    lastPresent = done;
    lastPresentedDimmed = screenDimmed;
    // Частоту подбираем только по кадрам, идущим подряд: после ожидания промежуток не показателен.
    const int64_t interval = presentStartUs - previousPresentUs;
    if (!frameContinuous || interval > 250000 || clocks.mode != PowerClocks::modeActive)
        clocks.frames.pause();
    else if (clocks.frames.frame(presentStartUs, interval, frameWorkUs, frameBudgetUs)) {
        char name[32];
        std::snprintf(name, sizeof name, "clock.arm.%d", FrameClock::at(clocks.frames.level).arm);
        perfTrace.mark(name);
    }
    frameContinuous = true;
    dimRedrawPending = false;
    statsFrames++;
}
// Следующие ветки управляют автоматическими проверками и снимками на Mac; обычный запуск их пропускает.
if (testLanguage && frame == 11) {
    bool ok = !settingsOpen && russianUi && readSettings(settingsPath).values[11] == 1 &&
              tr("Settings") == "Настройки" && transferRate(1024) == "1 КБ/с";
    fprintf(stderr, "language: %s\n", ok ? "PASS" : "FAIL");
    resultCode = ok ? 0 : 2;
    break;
}
if (testSettings && frame == 7) {
    bool ok = !settingsOpen && settings.values[0] == 2 && readSettings(settingsPath).values[0] == 2;
    fprintf(stderr, "settings: %s\n", ok ? "PASS" : "FAIL");
    resultCode = ok ? 0 : 2;
    break;
}
if (testLaunch && frame == 4) {
    bool ok = launchHistory.count("DEMO00004") && launchHistory["DEMO00004"].order > 0;
    fprintf(stderr, "launch history: %s\n", ok ? "PASS" : "FAIL");
    resultCode = ok ? 0 : 2;
    break;
}
if (testCategory && frame == 7) {
    bool ok = !categoryPicker && categoryOverrides.count("DEMO00004") &&
              categoryOverrides["DEMO00004"] == 2;
    fprintf(stderr, "category: %s\n", ok ? "PASS" : "FAIL");
    resultCode = ok ? 0 : 2;
    break;
}
if (testControls && frame == 6) {
    bool ok = category == 1 && selected == 1;
    fprintf(stderr, "controls: %s\n", ok ? "PASS" : "FAIL");
    if (!ok) {
        resultCode = 2;
        break;
    }
}
if (testControls && frame == 10 &&
    (!settingsOpen || settingsPage == 0 || category == settings.values[0])) {
    fprintf(stderr, "home: FAIL, could not leave the main page\n");
    resultCode = 2;
    break;
}
if (testControls && frame == 13) {
    bool ok = !settingsOpen && settingsPage == 0 && category == settings.values[0] &&
              selected == initialSelection(visible, apps, category);
    fprintf(stderr, "home: %s\n", ok ? "PASS" : "FAIL");
    resultCode = ok ? 0 : 2;
    break;
}
if (shot && maxFrames > 0 && ++frame >= maxFrames) {
    int outputW = screenWidth, outputH = screenHeight;
    SDL_GetRendererOutputSize(renderer, &outputW, &outputH);
    SDL_Surface *surface =
        SDL_CreateRGBSurfaceWithFormat(0, outputW, outputH, 32, SDL_PIXELFORMAT_ARGB8888);
    if (surface && SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888,
                                        surface->pixels, surface->pitch) == 0) {
        SDL_Surface *scaled = SDL_CreateRGBSurfaceWithFormat(0, screenWidth, screenHeight, 32,
                                                             SDL_PIXELFORMAT_ARGB8888);
        if (scaled && SDL_BlitScaled(surface, nullptr, scaled, nullptr) == 0)
            SDL_SaveBMP(scaled, shotPath.c_str());
        if (scaled)
            SDL_FreeSurface(scaled);
    }
    if (surface)
        SDL_FreeSurface(surface);
    break;
}
if (!shot)
    frame++;
// Сообщение о перезапуске или выходе уже на экране, теперь закрываемся.
if (restartRequested || exitRequested)
    quit = true;
