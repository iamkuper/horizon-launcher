#pragma once

// Меню поверх игры: «Продолжить» и «Закрыть игру».
// Рисуется поверх последнего кадра игры, который затемняется на 85%.
struct GameMenu {
    enum Item { resume, closeGame, itemCount };
    static constexpr Uint8 shade = 217; // 85% от 255.
    static constexpr int coverSize = 128, itemW = 320, itemH = 46, itemGap = 6;

    // Загрузка, которая идет прямо сейчас. С пустым названием не рисуется.
    struct Download {
        std::string title;
        uint64_t received = 0, total = 0;
        double bytesPerSecond = 0;
    };

    static std::string duration(uint64_t seconds) {
        const uint64_t minutes = seconds / 60, hours = minutes / 60;
        const std::string h = russianUi ? " ч" : " h", m = russianUi ? " мин" : " min";
        if (!minutes)
            return (russianUi ? "меньше минуты" : "less than a minute");
        if (!hours)
            return std::to_string(minutes) + m;
        return std::to_string(hours) + h +
               (minutes % 60 ? " " + std::to_string(minutes % 60) + m : "");
    }

    static void drawDownload(const Download &item) {
        if (item.title.empty())
            return;
        const int x = 50, y = 24, w = 330;
        const SDL_Color bright{242, 246, 250, 230}, soft{220, 230, 238, 170};
        std::string percent;
        if (item.total)
            percent = std::to_string(std::min<uint64_t>(100, item.received * 100 / item.total)) + "%";
        const int percentW = textWidth(percent, 15);
        text(x, y, fitTextToWidth(item.title, 15, w - percentW - 16), 15, bright);
        text(x + w - percentW, y, percent, 15, bright);
        roundRect(x, y + 25, w, 4, 2, {220, 230, 238, 55});
        if (item.total) {
            const int fill = (int)(w * std::min(1.0, (double)item.received / (double)item.total));
            if (fill > 0)
                roundRect(x, y + 25, fill, 4, 2, {65, 145, 255, 255});
        }
        text(x, y + 35, transferRate(item.bytesPerSecond), 12, soft);
        if (item.total > item.received && item.bytesPerSecond >= 1) {
            const std::string left =
                (russianUi ? "Осталось " : "Left: ") +
                duration((uint64_t)((item.total - item.received) / item.bytesPerSecond));
            text(x + w - textWidth(left, 12), y + 35, left, 12, soft);
        }
    }

    static const char *label(int item) {
        static const char *ru[] = {"Продолжить", "Закрыть игру"};
        static const char *en[] = {"Resume", "Close game"};
        return (russianUi ? ru : en)[item];
    }

    static void centered(int y, const std::string &value, int size, SDL_Color color,
                         bool heavy = false) {
        text((screenWidth - textWidth(value, size)) / 2, y, value, size, color, heavy);
    }

    static void draw(const std::string &title, SDL_Texture *cover, int selected,
                     uint64_t playedSeconds, const DeviceStatus &status, const Download &download) {
        rect(0, 0, screenWidth, screenHeight, {0, 0, 0, shade});
        drawStatus(status, false);
        drawDownload(download);
        const SDL_Rect box{(screenWidth - coverSize) / 2, 98, coverSize, coverSize};
        if (cover)
            SDL_RenderCopy(renderer, cover, nullptr, &box);
        else
            rect(box.x, box.y, box.w, box.h, {40, 52, 64, 255});
        centered(244, fitTextToWidth(title, 24, 760), 24, {245, 249, 252, 255}, true);
        centered(280, (russianUi ? "Время в игре: " : "Playing for ") + duration(playedSeconds), 15,
                 {220, 232, 242, 190});

        const int x = (screenWidth - itemW) / 2;
        for (int i = 0; i < itemCount; ++i) {
            const int y = 324 + i * (itemH + itemGap);
            const bool active = i == selected;
            if (active)
                roundRect(x, y, itemW, itemH, itemH / 2, {211, 228, 239, 58});
            centered(y + itemH / 2 - (int)std::round(32.f * 18 / 58.f), label(i), 18,
                     {244, 249, 252, (Uint8)(active ? 255 : 180)}, active);
        }
        // Игра закрывается сразу, поэтому предупреждаем до нажатия.
        if (selected == closeGame)
            centered(438, russianUi ? "Несохраненный прогресс будет потерян"
                                    : "Unsaved progress will be lost", 14, {230, 238, 244, 190});

        const std::string choose = russianUi ? "Выбрать" : "Select",
                          back = russianUi ? "Вернуться в игру" : "Back to game";
        const int width = 25 + textWidth(choose, 15) + 28 + 25 + textWidth(back, 15);
        int left = (screenWidth - width) / 2;
        const int labelY = 501 + 9 - (int)std::round(32.f * 15 / 58.f);
        buttonIcon(0, left, 501, 18, 220);
        text(left + 25, labelY, choose, 15, {230, 238, 244, 220});
        left += 25 + textWidth(choose, 15) + 28;
        buttonIcon(4, left, 501, 18, 220);
        text(left + 25, labelY, back, 15, {230, 238, 244, 220});
    }
};
