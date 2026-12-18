// Обработчики ввода разделены по экрану. Диспетчер сохраняет приоритет модальных окон.
auto handleAppListEvent = [&](const SDL_Event &e) {
    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        auto key = e.key.keysym.sym;
        if (key == SDLK_ESCAPE)
            closeAppList();
        else if (key == SDLK_UP || key == SDLK_DOWN) {
            const int direction = key == SDLK_UP ? -1 : 1;
            appListRepeat.press(direction, SDL_GetTicks());
            moveAppList(direction);
        } else if (key == SDLK_x)
            askAppListDelete();
    } else if (e.type == SDL_KEYUP) {
        if (e.key.keysym.sym == SDLK_UP || e.key.keysym.sym == SDLK_DOWN)
            appListRepeat.release(e.key.keysym.sym == SDLK_UP ? -1 : 1);
    } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        auto button = e.cbutton.button;
        if (button == SDL_CONTROLLER_BUTTON_B || button == SDL_CONTROLLER_BUTTON_START)
            closeAppList();
        else if (button == SDL_CONTROLLER_BUTTON_DPAD_UP || button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) {
            const int direction = button == SDL_CONTROLLER_BUTTON_DPAD_UP ? -1 : 1;
            appListRepeat.press(direction, SDL_GetTicks());
            moveAppList(direction);
        } else if (button == SDL_CONTROLLER_BUTTON_X)
            askAppListDelete();
    } else if (e.type == SDL_CONTROLLERBUTTONUP) {
        if (e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_UP ||
            e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
            appListRepeat.release(e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_UP ? -1 : 1);
    } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
        appListDragY = e.button.y;
        appListDragFirst = appListFirst;
        appListDragged = false;
    } else if (e.type == SDL_MOUSEMOTION && appListDragY >= 0) {
        const int moved = appListDragY - e.motion.y;
        if (std::abs(moved) > 14)
            appListDragged = true;
        if (appListDragged) {
            appListKeepChoice = true;
            appListFirst = appListDragFirst + moved / appListStep;
            clampAppList(false);
        }
    } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
        const bool tap = appListDragY >= 0 && !appListDragged;
        appListDragY = -1;
        if (!tap)
            return;
        const int x = e.button.x, y = e.button.y;
        if (y >= 494) {
            int backX = 50;
            if (appListCanDelete()) {
                const int end = 50 + 25 + textWidth("Delete application", 15);
                if (x >= 50 && x < end) {
                    askAppListDelete();
                    return;
                }
                backX = end + 34;
            }
            if (x >= backX && x < backX + 25 + textWidth("Back", 15))
                closeAppList();
        } else if (y >= appListTop && y < appListTop + appListRows * appListStep) {
            const int row = appListFirst + (y - appListTop) / appListStep;
            if (row < (int)appList.size()) {
                appListKeepChoice = true;
                appListChoice = row;
            }
        }
    }
};
auto handleSettingsEvent = [&](const SDL_Event &e, bool &redraw) {
    if (appListOpen) {
        handleAppListEvent(e);
        return;
    }
    if (transferOpen) {
        bool back = false;
        if (e.type == SDL_KEYDOWN && !e.key.repeat)
            back = e.key.keysym.sym == SDLK_ESCAPE;
        else if (e.type == SDL_CONTROLLERBUTTONDOWN)
            back = e.cbutton.button == SDL_CONTROLLER_BUTTON_B ||
                   e.cbutton.button == SDL_CONTROLLER_BUTTON_START;
        else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
            back = e.button.y >= 494 && e.button.x >= 50 &&
                   e.button.x < 75 + textWidth("Back", 15);
        if (back) {
            transferOpen = false;
            redraw = true;
        }
        return;
    }
    if (fullResetConfirm) {
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            if (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_SPACE)
                confirmFullReset();
            else if (e.key.keysym.sym == SDLK_ESCAPE)
                fullResetConfirm = false;
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A)
                confirmFullReset();
            else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_B || e.cbutton.button == SDL_CONTROLLER_BUTTON_START)
                fullResetConfirm = false;
        } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
            if (e.button.y >= 310 && e.button.y <= 365) {
                if (e.button.x >= 300 && e.button.x < 480)
                    confirmFullReset();
                else if (e.button.x >= 480 && e.button.x <= 660)
                    fullResetConfirm = false;
            }
        }
        redraw = true;
        return;
    }
    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        auto k = e.key.keysym.sym;
        if (aboutOpen) {
            if (k == SDLK_ESCAPE || k == SDLK_RETURN)
                aboutOpen = false;
        } else if (k == SDLK_ESCAPE || k == SDLK_s) {
            if (settingsPage > 0) {
                settingsPage = 0;
                settingsChoice = settingsGroupChoice;
            } else
                settingsOpen = false;
        } else if (settingsPage == 0) {
            if (k == SDLK_UP)
                settingsChoice = (settingsChoice + settingsGroupCount - 1) % settingsGroupCount;
            else if (k == SDLK_DOWN)
                settingsChoice = (settingsChoice + 1) % settingsGroupCount;
            else if (k == SDLK_RETURN || k == SDLK_SPACE) {
                settingsGroupChoice = settingsChoice;
                settingsPage = settingsGroupChoice + 1;
                settingsChoice = 0;
            }
        } else {
            const SettingGroup &group = settingsGroups[settingsPage - 1];
            if (k == SDLK_UP)
                settingsChoice = (settingsChoice + group.count - 1) % group.count;
            else if (k == SDLK_DOWN)
                settingsChoice = (settingsChoice + 1) % group.count;
            else if (k == SDLK_LEFT)
                changeSetting(-1);
            else if (k == SDLK_RIGHT || k == SDLK_RETURN || k == SDLK_SPACE)
                changeSetting(1);
        }
    } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        auto b = e.cbutton.button;
        if (aboutOpen) {
            if (b == SDL_CONTROLLER_BUTTON_B || b == SDL_CONTROLLER_BUTTON_A)
                aboutOpen = false;
        } else if (b == SDL_CONTROLLER_BUTTON_B || b == SDL_CONTROLLER_BUTTON_START) {
            if (settingsPage > 0) {
                settingsPage = 0;
                settingsChoice = settingsGroupChoice;
            } else
                settingsOpen = false;
        } else if (settingsPage == 0) {
            if (b == SDL_CONTROLLER_BUTTON_DPAD_UP)
                settingsChoice = (settingsChoice + settingsGroupCount - 1) % settingsGroupCount;
            else if (b == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
                settingsChoice = (settingsChoice + 1) % settingsGroupCount;
            else if (b == SDL_CONTROLLER_BUTTON_A) {
                settingsGroupChoice = settingsChoice;
                settingsPage = settingsGroupChoice + 1;
                settingsChoice = 0;
            }
        } else {
            const SettingGroup &group = settingsGroups[settingsPage - 1];
            if (b == SDL_CONTROLLER_BUTTON_DPAD_UP)
                settingsChoice = (settingsChoice + group.count - 1) % group.count;
            else if (b == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
                settingsChoice = (settingsChoice + 1) % group.count;
            else if (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT)
                changeSetting(-1);
            else if (b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT || b == SDL_CONTROLLER_BUTTON_A)
                changeSetting(1);
        }
    } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
        int mx = e.button.x, my = e.button.y;
        (void)mx;
        if (settingsPage == 0) {
            if (my >= settingsTop && my < settingsTop + settingsGroupCount * 48) {
                int item = (my - settingsTop) / 48;
                settingsChoice = item;
                settingsGroupChoice = item;
                settingsPage = item + 1;
                settingsChoice = 0;
            }
        } else {
            const SettingGroup &group = settingsGroups[settingsPage - 1];
            if (my >= settingsTop && my < settingsTop + group.count * 58) {
                int item = (my - settingsTop) / 58;
                settingsChoice = item;
                int row = selectedSetting();
                if (row == 12 || row == 13 || row == 28 || row == 14 || row == 19 || row == 20 || row == 21 ||
                    row == 22 || row == 23 || row == 25 || row == 26 || row == 27 || row == 29 || row == 30 || row == 31 || row == 32 ||
                    row == 33)
                    changeSetting(1);
            }
        }
    }
};

auto handleCategoryEvent = [&](const SDL_Event &e, bool &redraw) {
    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        auto k = e.key.keysym.sym;
        if (k == SDLK_ESCAPE) {
            categoryPicker = false;
        } else if (k == SDLK_LEFT || k == SDLK_UP)
            categoryChoice = (categoryChoice + tabCount - 1) % tabCount;
        else if (k == SDLK_RIGHT || k == SDLK_DOWN)
            categoryChoice = (categoryChoice + 1) % tabCount;
        else if (k == SDLK_RETURN || k == SDLK_SPACE)
            saveCategory();
    } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        auto b = e.cbutton.button;
        if (b == SDL_CONTROLLER_BUTTON_B)
            categoryPicker = false;
        else if (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT || b == SDL_CONTROLLER_BUTTON_DPAD_UP)
            categoryChoice = (categoryChoice + tabCount - 1) % tabCount;
        else if (b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT || b == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
            categoryChoice = (categoryChoice + 1) % tabCount;
        else if (b == SDL_CONTROLLER_BUTTON_A)
            saveCategory();
    } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
        int mx = e.button.x, my = e.button.y;
        if (mx >= 290 && mx < 670 && my >= 170 && my < 410) {
            int choice = (my - 170) / 40;
            if (choice >= 0 && choice < tabCount) {
                categoryChoice = choice;
                saveCategory();
            }
        }
    } else if (e.type == SDL_KEYUP) {
        if (e.key.keysym.sym == SDLK_LEFT)
            keyRepeat.release(-1);
        else if (e.key.keysym.sym == SDLK_RIGHT)
            keyRepeat.release(1);
    } else if (e.type == SDL_CONTROLLERBUTTONUP) {
        if (e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_LEFT)
            padRepeat.release(-1);
        else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT)
            padRepeat.release(1);
    }
};

auto handleStoreEvent = [&](const SDL_Event &e, bool &redraw) {
    if (storeIntroPhase) {
        if (e.type == SDL_QUIT)
            quit = true;
        return;
    }
    if (storeDetail >= 0) {
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            auto k = e.key.keysym.sym;
            if (k == SDLK_ESCAPE || k == SDLK_BACKSPACE)
                closeStoreDetail();
            else if (k == SDLK_LEFT || k == SDLK_q)
                moveStoreGallery(-1);
            else if (k == SDLK_RIGHT || k == SDLK_e)
                moveStoreGallery(1);
            else if (k == SDLK_UP)
                storeDetailScroll = std::max(0, storeDetailScroll - 40);
            else if (k == SDLK_DOWN)
                storeDetailScroll += 40;
            else if ((k == SDLK_p && storeDownloadState() == 1) ||
                     (k == SDLK_f && storeDownloadState() == 2))
                storeDownloadAction();
            else if (k == SDLK_x)
                cancelStoreDownload();
            else if (k == SDLK_RETURN || k == SDLK_SPACE)
                storePrimaryAction();
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            auto b = e.cbutton.button;
            if (b == SDL_CONTROLLER_BUTTON_B) {
                closeStoreDetail();
            } else if (b == SDL_CONTROLLER_BUTTON_Y && storeDownloadState())
                storeDownloadAction();
            else if (b == SDL_CONTROLLER_BUTTON_X)
                cancelStoreDownload();
            else if (b == SDL_CONTROLLER_BUTTON_A)
                storePrimaryAction();
            else if (b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER ||
                     b == SDL_CONTROLLER_BUTTON_DPAD_LEFT)
                moveStoreGallery(-1);
            else if (b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER ||
                     b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT)
                moveStoreGallery(1);
            else if (b == SDL_CONTROLLER_BUTTON_DPAD_UP)
                storeDetailScroll = std::max(0, storeDetailScroll - 40);
            else if (b == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
                storeDetailScroll += 40;
        } else if (e.type == SDL_MOUSEWHEEL) {
            if (e.wheel.x)
                moveStoreGallery(e.wheel.x > 0 ? -1 : 1);
            else
                storeDetailScroll = std::max(0, storeDetailScroll - e.wheel.y * 40);
        } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
            auto footer = storeFooterLayout();
            int x = e.button.x;
            if (e.button.y >= 490) {
                if (footer.download >= 0 && x >= footer.download &&
                    x < footer.download + 25 + textWidth(storeDownloadState() == 1
                        ? tr("Pause download") : tr("Resume download"), 15))
                    storeDownloadAction();
                else if (footer.cancel >= 0 && x >= footer.cancel &&
                         x < footer.cancel + 25 + textWidth(tr("Cancel"), 15))
                    cancelStoreDownload();
                else if (x >= footer.back &&
                    x < footer.back + 25 + textWidth(russianUi ? "Назад" : "Back", 15))
                    closeStoreDetail();
                else if (footer.install >= 0 && x >= footer.install &&
                         x < footer.install + 25 +
                                 textWidth(storeAction().second, 15))
                    storePrimaryAction();
                else if (footer.gallery >= 0 && x >= footer.gallery &&
                         x < footer.gallery + 50 +
                                 textWidth(russianUi ? "Скриншоты" : "Screenshots", 15))
                    moveStoreGallery(x < footer.gallery + 24 ? -1 : 1);
            } else if (e.button.y >= 76 && e.button.y < 150 && x >= 690)
                storePrimaryAction();
        }
        redraw = true;
        return;
    }
    if (e.type == SDL_TEXTINPUT && storeSearchFocused) {
        char textDetail[64];
        std::snprintf(textDetail, sizeof(textDetail), "len=%u replace=%d keyboard=%d",
                      (unsigned)std::strlen(e.text.text), storeSearchReplaceOnInput ? 1 : 0,
                      storeKeyboardOpen ? 1 : 0);
        startupLog.mark("store.search.text_input", textDetail);
#ifdef __vita__
        if (storeSearchReplaceOnInput) {
            storeSearch = e.text.text;
            storeSearchReplaceOnInput = false;
        } else
            storeSearch = e.text.text;
#else
        storeSearch += e.text.text;
#endif
        rebuildStoreFilter();
    } else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        auto k = e.key.keysym.sym;
        if (storeKeyboardOpen) {
            char kd[64];
            std::snprintf(kd, sizeof(kd), "sym=%d shown=%d", (int)k,
                          SDL_IsScreenKeyboardShown(window) == SDL_TRUE ? 1 : 0);
            startupLog.mark("store.search.key_down", kd);
        }
        if (k == SDLK_ESCAPE) {
            if (storeKeyboardOpen) {
                if (SDL_IsScreenKeyboardShown(window) != SDL_TRUE) {
                    storeKeyboardOpen = false;
                    storeSearchFocused = false;
                    storeSearchReplaceOnInput = false;
                    startupLog.mark("store.search.escape_close");
                }
            } else if (!storeSearch.empty()) {
                storeSearch.clear();
                rebuildStoreFilter();
            } else {
                storeOpen = false;
                SDL_StopTextInput();
            }
        } else if (k == SDLK_SPACE && !storeKeyboardOpen) {
            openStoreDetail();
        } else if (k == SDLK_t) {
            startStoreSearchInput("keyboard");
        } else if (k == SDLK_q && !storeKeyboardOpen)
            changeStoreCategory(-1);
        else if (k == SDLK_e && !storeKeyboardOpen)
            changeStoreCategory(1);
        else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !storeKeyboardOpen &&
                 !storeSearchFocused) {
            openStoreDetail();
        } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
            if (storeKeyboardOpen)
                startupLog.mark("store.search.enter");
            storeSearchFocused = false;
            storeKeyboardOpen = false;
            if (storeSearchReplaceOnInput) {
                storeSearch.clear();
                storeSearchReplaceOnInput = false;
                rebuildStoreFilter();
            }
        } else if (!storeKeyboardOpen && k == SDLK_BACKSPACE) {
            eraseLastUtf8(storeSearch);
            rebuildStoreFilter();
        } else if (!storeKeyboardOpen && k == SDLK_LEFT)
            moveStoreSelection(-1, 0);
        else if (!storeKeyboardOpen && k == SDLK_RIGHT)
            moveStoreSelection(1, 0);
        else if (!storeKeyboardOpen && k == SDLK_UP)
            moveStoreSelection(0, -1);
        else if (!storeKeyboardOpen && k == SDLK_DOWN)
            moveStoreSelection(0, 1);
    } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        auto b = e.cbutton.button;
        if (storeKeyboardOpen) {
            char bd[64];
            std::snprintf(bd, sizeof(bd), "button=%u shown=%d", (unsigned)b,
                          SDL_IsScreenKeyboardShown(window) == SDL_TRUE ? 1 : 0);
            startupLog.mark("store.search.pad_button", bd);
        } else if (b == SDL_CONTROLLER_BUTTON_A) {
            openStoreDetail();
        } else if (b == SDL_CONTROLLER_BUTTON_B) {
            storeOpen = false;
            storeNavRepeat = storeCategoryRepeat = 0;
            SDL_StopTextInput();
        } else if (b == SDL_CONTROLLER_BUTTON_Y) {
            startStoreSearchInput("triangle");
        } else if (b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) {
            changeStoreCategory(-1);
            storeCategoryRepeat = -1;
            nextStoreCategoryRepeat = SDL_GetTicks() + 350;
        } else if (b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) {
            changeStoreCategory(1);
            storeCategoryRepeat = 1;
            nextStoreCategoryRepeat = SDL_GetTicks() + 350;
        } else if (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT) {
            moveStoreSelection(-1, 0);
            storeNavRepeat = 1;
            nextStoreNavRepeat = SDL_GetTicks() + 350;
        } else if (b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) {
            moveStoreSelection(1, 0);
            storeNavRepeat = 2;
            nextStoreNavRepeat = SDL_GetTicks() + 350;
        } else if (b == SDL_CONTROLLER_BUTTON_DPAD_UP) {
            moveStoreSelection(0, -1);
            storeNavRepeat = 3;
            nextStoreNavRepeat = SDL_GetTicks() + 350;
        } else if (b == SDL_CONTROLLER_BUTTON_DPAD_DOWN) {
            moveStoreSelection(0, 1);
            storeNavRepeat = 4;
            nextStoreNavRepeat = SDL_GetTicks() + 350;
        }
    } else if (e.type == SDL_CONTROLLERBUTTONUP) {
        auto b = e.cbutton.button;
        if (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT && storeNavRepeat == 1)
            storeNavRepeat = 0;
        else if (b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT && storeNavRepeat == 2)
            storeNavRepeat = 0;
        else if (b == SDL_CONTROLLER_BUTTON_DPAD_UP && storeNavRepeat == 3)
            storeNavRepeat = 0;
        else if (b == SDL_CONTROLLER_BUTTON_DPAD_DOWN && storeNavRepeat == 4)
            storeNavRepeat = 0;
        if (b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER && storeCategoryRepeat < 0)
            storeCategoryRepeat = 0;
        else if (b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER && storeCategoryRepeat > 0)
            storeCategoryRepeat = 0;
    } else if (e.type == SDL_MOUSEWHEEL) {
        if (e.wheel.y > 0)
            storeScrollY = std::max(0.f, storeScrollY - storeCardStepY);
        else {
            int rows = ((int)storeFiltered.size() + storeGridColumns - 1) / storeGridColumns;
            float innerHeight = storeListViewH - 2 * storeGridPadY;
            float contentHeight = rows > 0 ? (rows - 1) * (float)storeCardStepY + storeCardH : 0;
            float maxScroll = std::max(0.f, contentHeight - innerHeight);
            storeScrollY = std::min(maxScroll, storeScrollY + storeCardStepY);
        }
    } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
        int mx = e.button.x, my = e.button.y;
        if (mx >= 300 && mx < 660 && my >= 22 && my < 58) {
            startStoreSearchInput("touch");
        } else {
            storeSearchFocused = false;
            storeKeyboardOpen = false;
            SDL_StopTextInput();
            if (my >= storeFilterY && my < storeFilterY + storeFilterH && mx >= storeListX &&
                mx < storeListRight) {
                int x = storeListX - (int)storeCategoryScroll;
                for (size_t c = 0; c < storeCategories.size(); ++c) {
                    int width =
                        textWidth(storeCategoryLabel(storeCategories[c], russianUi), 13) + 27;
                    if (mx >= x && mx < x + width) {
                        storeCategorySelected = (int)c;
                        rebuildStoreFilter();
                        ensureStoreCategoryVisible();
                        break;
                    }
                    x += width;
                }
            } else if (mx >= storeListX && mx < storeListRight && my >= storeListY &&
                       my < storeListY + storeListViewH) {
                int col = (mx - (storeListX + storeGridPadX)) / storeCardStepX;
                int row = (my - storeListY - storeGridPadY + (int)storeScrollY) / storeCardStepY;
                int x = storeListX + storeGridPadX + col * storeCardStepX,
                    y = storeListY + storeGridPadY + row * storeCardStepY - (int)storeScrollY;
                if (col >= 0 && col < storeGridColumns && mx < x + storeCardW && my >= y &&
                    my < y + storeCardH) {
                    int item = row * storeGridColumns + col;
                    if (item >= 0 && item < (int)storeFiltered.size()) {
                        storeSelection = item;
                        openStoreDetail();
                    }
                }
            }
        }
    }
};

auto handleLibraryEvent = [&](const SDL_Event &e, bool &redraw) {
    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        auto k = e.key.keysym.sym;
        if (k == SDLK_ESCAPE)
            quit = true;
        else if (k == SDLK_LEFT) {
            selected = std::max(0, selected - 1);
            keyRepeat.press(-1, SDL_GetTicks());
        } else if (k == SDLK_RIGHT) {
            selected = std::min((int)visible.size() - 1, selected + 1);
            keyRepeat.press(1, SDL_GetTicks());
        } else if (k == SDLK_RETURN || k == SDLK_SPACE)
            launch();
        else if (k == SDLK_p)
            pauseSelectedDownload();
        else if (k == SDLK_x)
            cancelSelectedDownload();
        else if (k == SDLK_f)
            queueSelectedUpdate();
        else if (k == SDLK_s) {
            keyRepeat.direction = padRepeat.direction = 0;
            openSettings();
        } else if (k == SDLK_c) {
            keyRepeat.direction = padRepeat.direction = 0;
            openConfigure();
        } else if (k == SDLK_q)
            changeCategory(-1);
        else if (k == SDLK_e)
            changeCategory(1);
    } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        auto b = e.cbutton.button;
        if (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT) {
            selected = std::max(0, selected - 1);
            padRepeat.press(-1, SDL_GetTicks());
        } else if (b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) {
            selected = std::min((int)visible.size() - 1, selected + 1);
            padRepeat.press(1, SDL_GetTicks());
        } else if (b == SDL_CONTROLLER_BUTTON_A)
            launch();
        else if (b == SDL_CONTROLLER_BUTTON_B)
            cancelSelectedDownload();
        else if (b == SDL_CONTROLLER_BUTTON_Y) {
            const UpdateProgress progress = updates.snapshot();
            if (!visible.empty() && progress.id == apps[visible[selected]].id && progress.phase == 1)
                pauseSelectedDownload();
            else
                queueSelectedUpdate();
        } else if (b == SDL_CONTROLLER_BUTTON_START) {
            keyRepeat.direction = padRepeat.direction = 0;
            openSettings();
        } else if (b == SDL_CONTROLLER_BUTTON_X) {
            keyRepeat.direction = padRepeat.direction = 0;
            openConfigure();
        } else if (b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER)
            changeCategory(-1);
        else if (b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)
            changeCategory(1);
    } else if (e.type == SDL_KEYUP) {
        if (e.key.keysym.sym == SDLK_LEFT)
            keyRepeat.release(-1);
        else if (e.key.keysym.sym == SDLK_RIGHT)
            keyRepeat.release(1);
    } else if (e.type == SDL_CONTROLLERBUTTONUP) {
        if (e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_LEFT)
            padRepeat.release(-1);
        else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT)
            padRepeat.release(1);
    } else if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
        keyRepeat.direction = padRepeat.direction = 0;
    } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
        int mx = e.button.x, my = e.button.y;
        int index = visible.empty() ? -1 : visible[selected];
        const UpdateProgress clickProgress = updates.snapshot();
        auto footer = footerPositions(index);
        int actionX = footer[0], categoryX = footer[2];
        bool queuedAction = index >= 0 && updates.isQueued(apps[index].id);
        std::string actionLabel =
            index >= 0
                ? (apps[index].isVpk ? (queuedAction ? tr("Installation queued") : tr("Install"))
                                     : (queuedAction ? tr("Update queued")
                                                     : (updates.hasDownloadedUpdate(apps[index])
                                                            ? tr("Install")
                                                            : tr("Update"))))
                : "";
        const int cancelX = cancelPromptX(index, clickProgress);
        if (my >= 495 && my < 525 && cancelX >= 0 && mx >= cancelX &&
            mx < cancelX + 25 + textWidth(tr("Cancel"), 15)) {
            cancelSelectedDownload();
        } else if (my >= 495 && my < 525 && index >= 0 && updates.isManuallyPaused(apps[index].id) &&
            mx >= 50 && mx < 75 + textWidth(tr("Resume download"), 15)) {
            updates.resumeDownload(apps[index].id);
        } else if (my >= 495 && my < 525 && index >= 0 &&
                   clickProgress.id == apps[index].id && clickProgress.phase == 1 &&
                   mx >= downloadPauseX(clickProgress) &&
                   mx < downloadPauseX(clickProgress) + 25 + textWidth(tr("Pause download"), 15) &&
                   updates.pauseDownload(apps[index].id)) {
            // Нажатие на подсказку паузы.
        } else if (my >= 495 && my < 525 && actionX >= 0 && mx >= actionX &&
            mx < actionX + 25 + textWidth(actionLabel, 15)) {
            if (!queuedAction)
                queueSelectedUpdate();
        } else if (my >= 495 && my < 525 && mx >= categoryX &&
                   mx < categoryX + 25 + textWidth(tr("Configure"), 15)) {
            keyRepeat.direction = padRepeat.direction = 0;
            openConfigure();
        } else if (my >= tabY && my < tabY + tabH) {
            auto categories = availableCategories();
            int x = tabStartX;
            for (int c : categories) {
                int width = tabWidth(c);
                if (mx >= x && mx < x + width) {
                    category = c;
                    selected = 0;
                    refresh(true, false);
                    break;
                }
                x += width + tabGap;
            }
        } else if (my >= cardY && my < cardY + cardSize) {
            for (size_t j = 0; j < visible.size(); j++) {
                int x = j < cardPositions.size() ? cardX - 4 + cardPositions[j] - (int)scroll +
                                                       ((int)j == selected ? 4 : 0)
                                                 : cardX + (int)j * cardStep - (int)scroll;
                int side = j < cardSides.size() ? cardSides[j] : cardSize;
                if (mx >= x && mx < x + side) {
                    if (selected == (int)j)
                        launch();
                    else
                        selected = j;
                    break;
                }
            }
        }
    }
};

// Подтверждаем треугольником: повторное нажатие кнопки, открывшей окно, ничего не удаляет.
auto handleConfirmEvent = [&](const SDL_Event &e, auto confirm, auto close) {
    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        if (e.key.keysym.sym == SDLK_y)
            confirm();
        else if (e.key.keysym.sym == SDLK_ESCAPE)
            close();
    } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        if (e.cbutton.button == SDL_CONTROLLER_BUTTON_Y)
            confirm();
        else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_B)
            close();
    } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT &&
               e.button.y >= 310 && e.button.y <= 365) {
        if (e.button.x >= 270 && e.button.x < 480)
            confirm();
        else if (e.button.x >= 480 && e.button.x <= 690)
            close();
    }
};

auto configureMove = [&](int direction) {
    const int count = (int)configureItems.size();
    configureChoice = (configureChoice + direction + count) % count;
};
auto handleConfigureEvent = [&](const SDL_Event &e) {
    if (renameOpen) {
        if (e.type == SDL_TEXTINPUT) {
            if (renameReplace) {
                renameDraft.clear();
                renameReplace = false;
            }
            if (renameDraft.size() + std::strlen(e.text.text) <= 160)
                renameDraft += e.text.text;
        } else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            if (e.key.keysym.sym == SDLK_ESCAPE)
                closeRename(false);
            else if (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_KP_ENTER)
                closeRename(true);
            else if (e.key.keysym.sym == SDLK_BACKSPACE) {
                renameReplace = false;
                eraseLastUtf8(renameDraft);
            }
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_B &&
                   SDL_IsScreenKeyboardShown(window) != SDL_TRUE)
            closeRename(false);
        return;
    }
    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        auto key = e.key.keysym.sym;
        if (key == SDLK_ESCAPE)
            configureOpen = false;
        else if (key == SDLK_UP)
            configureMove(-1);
        else if (key == SDLK_DOWN)
            configureMove(1);
        else if (key == SDLK_RETURN || key == SDLK_SPACE)
            configureAction();
    } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        auto button = e.cbutton.button;
        if (button == SDL_CONTROLLER_BUTTON_B)
            configureOpen = false;
        else if (button == SDL_CONTROLLER_BUTTON_DPAD_UP)
            configureMove(-1);
        else if (button == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
            configureMove(1);
        else if (button == SDL_CONTROLLER_BUTTON_A)
            configureAction();
    } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT &&
               e.button.x >= 290 && e.button.x < 670 && e.button.y >= configureRowsY &&
               e.button.y < configureRowsY + (int)configureItems.size() * configureRowStep) {
        configureChoice = (e.button.y - configureRowsY) / configureRowStep;
        configureAction();
    }
};

auto handleDownloadsEvent = [&](const SDL_Event &e) {
    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        auto key = e.key.keysym.sym;
        if (key == SDLK_ESCAPE || key == SDLK_TAB)
            downloadsOpen = false;
        else if (key == SDLK_UP || key == SDLK_DOWN)
            downloadsMove(key == SDLK_UP ? -1 : 1);
        else if (key == SDLK_p)
            downloadsPause();
        else if (key == SDLK_x)
            downloadsCancel();
    } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        auto button = e.cbutton.button;
        if (button == SDL_CONTROLLER_BUTTON_B || button == SDL_CONTROLLER_BUTTON_BACK)
            downloadsOpen = false;
        else if (button == SDL_CONTROLLER_BUTTON_DPAD_UP || button == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
            downloadsMove(button == SDL_CONTROLLER_BUTTON_DPAD_UP ? -1 : 1);
        else if (button == SDL_CONTROLLER_BUTTON_Y)
            downloadsPause();
        else if (button == SDL_CONTROLLER_BUTTON_X)
            downloadsCancel();
    } else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
        const auto tasks = downloadTasks();
        const int x = e.button.x, y = e.button.y;
        if (y >= 490) {
            const DownloadsFooter footer = downloadsFooter(tasks);
            auto hit = [&](int from, const std::string &label) {
                return from >= 0 && x >= from && x < from + 25 + textWidth(label, 15);
            };
            if (footer.pause >= 0 && hit(footer.pause, taskPauseLabel(tasks[downloadsChoice])))
                downloadsPause();
            else if (hit(footer.cancel, tr("Cancel")))
                downloadsCancel();
            else if (hit(footer.back, tr("Back")))
                downloadsOpen = false;
        } else if (y >= downloadsTop && y < downloadsTop + downloadsRows * downloadsStep) {
            const int row = downloadsFirstRow() + (y - downloadsTop) / downloadsStep;
            if (row < (int)tasks.size()) {
                downloadsChoice = row;
                downloadsSelected = tasks[row].id;
            }
        }
    }
};
auto openDownloads = [&]() {
    keyRepeat.direction = padRepeat.direction = 0;
    storeNavRepeat = storeCategoryRepeat = 0;
    downloadsSelected.clear();
    downloadsChoice = 0;
    downloadsOpen = true;
};
// Открывает экран загрузок по Select или нажатию на плашку.
auto opensDownloads = [&](const SDL_Event &e) {
    if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK)
        return downloadsAvailable();
    if (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_TAB)
        return downloadsAvailable();
    if (e.type != SDL_MOUSEBUTTONUP || e.button.button != SDL_BUTTON_LEFT)
        return false;
    const SDL_Point point{e.button.x, e.button.y};
    return downloadsAvailable() && SDL_PointInRect(&point, &downloadPlateBox) == SDL_TRUE;
};

// Закрывает все экраны и показывает начальную категорию библиотеки. Загрузки и удаление продолжаются.
auto goHome = [&]() {
    cancelConfirmId.clear();
    pluginDialog = PluginDialog::none;
    uninstallConfirm = fullResetConfirm = downloadsOpen = configureOpen = false;
    aboutOpen = transferOpen = categoryPicker = false;
    if (renameOpen)
        closeRename(false);
    if (appListOpen)
        closeAppList();
    settingsOpen = false;
    settingsPage = 0;
    if (storeKeyboardOpen || storeOpen)
        SDL_StopTextInput();
    storeKeyboardOpen = storeSearchFocused = storeSearchReplaceOnInput = false;
    if (storeDetail >= 0)
        closeStoreDetail();
    storeOpen = false;
    storeIntroPhase = 0;
    storeNavRepeat = storeCategoryRepeat = 0;
    keyRepeat.direction = padRepeat.direction = stickRepeat.direction = 0;
    category = settings.values[0];
    selected = 0;
    refresh(true, false);
};

auto handleInputEvent = [&](const SDL_Event &e, bool &redraw) {
    if (e.type == SDL_APP_TERMINATING || e.type == SDL_QUIT ||
        (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE)) {
        startupLog.mark("app.termination.requested");
        quit = true;
        return;
    }
    if (!menuBackdrop.empty()) {
        // Проверка меню на Mac: остальной интерфейс кнопок не получает.
        if (e.type == SDL_KEYDOWN) {
            const SDL_Keycode key = e.key.keysym.sym;
            if (key == SDLK_UP || key == SDLK_DOWN)
                menuItem = (menuItem + (key == SDLK_DOWN ? 1 : menuItems - 1)) % menuItems;
            else if (menuItem == menuClock &&
                     (key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_RETURN))
                menuClockMode = (menuClockMode + (key == SDLK_LEFT ? gameClockModes - 1 : 1)) %
                                gameClockModes;
            else if (key == SDLK_RETURN || key == SDLK_ESCAPE)
                quit = true;
            lastInput = SDL_GetTicks();
        }
        redraw = true;
        return;
    }
    if (e.type == SDL_JOYAXISMOTION || e.type == SDL_CONTROLLERAXISMOTION)
        return;
    const bool physicalInput = e.type == SDL_KEYDOWN || e.type == SDL_CONTROLLERBUTTONDOWN ||
                               e.type == SDL_JOYBUTTONDOWN || e.type == SDL_JOYHATMOTION ||
                               e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEMOTION ||
                               e.type == SDL_FINGERDOWN || e.type == SDL_FINGERMOTION;
#ifdef __vita__
    if (physicalInput)
        leavePowerSuspend("input");
#endif
    // Ввод, доставленный Horizon, служит запасным признаком возврата,
    // если оболочка не прислала событие фокуса.
    if (physicalInput && !storeKeyboardOpen && systemUiPausedDownloads)
        resumeDownloadsFromSystemUi();
    if (wasDimmed && physicalInput) {
        lastInput = SDL_GetTicks();
        wakeInputAt = lastInput;
        wakeFramePending = true;
        redraw = true;
        startupLog.mark("dim.wake.input");
    }
    if (physicalInput && idleDisplayOff) {
        idleDisplayOff = false;
        redraw = true;
    }
    if (e.type == SDL_APP_WILLENTERBACKGROUND) {
        clocks.restore();
        pauseDownloadsForSystemUi();
        startupLog.mark("power.app.background");
        ftpRestartPending = true;
        ftp.stop();
        webTransfer.stop();
        localName.stop();
    }
    if (e.type == SDL_APP_DIDENTERFOREGROUND) {
#ifdef __vita__
        leavePowerSuspend("foreground");
#endif
        resumeDownloadsFromSystemUi();
        startupLog.mark("power.app.foreground");
        ftpRestartPending = true;
        lastInput = SDL_GetTicks();
        idleDisplayOff = false;
        redraw = true;
    }
#ifdef __vita__
    if (e.type == SDL_WINDOWEVENT && !storeKeyboardOpen) {
        if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
            pauseDownloadsForSystemUi();
        else if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)
            resumeDownloadsFromSystemUi();
    }
#endif
    redraw = true;
    if (physicalInput)
        lastInput = SDL_GetTicks();
    if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_HOME)
        goHome();
    else if (pluginDialog != PluginDialog::none)
        handleConfirmEvent(e, confirmPluginDialog, closePluginDialog);
    else if (!cancelConfirmId.empty())
        handleConfirmEvent(e, confirmCancelDownload, [&] { cancelConfirmId.clear(); });
    else if (uninstallConfirm)
        handleConfirmEvent(e, confirmUninstall, [&] { uninstallConfirm = false; });
    else if (downloadsOpen)
        handleDownloadsEvent(e);
    else if (opensDownloads(e))
        openDownloads();
    else if (configureOpen || renameOpen)
        handleConfigureEvent(e);
    else if (settingsOpen)
        handleSettingsEvent(e, redraw);
    else if (categoryPicker)
        handleCategoryEvent(e, redraw);
    else if (storeOpen)
        handleStoreEvent(e, redraw);
    else
        handleLibraryEvent(e, redraw);
};
