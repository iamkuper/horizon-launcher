#pragma once

// Меню поверх игры: «Продолжить», «Закрыть игру», «LiveArea».
// Рисуется поверх последнего кадра игры, который затемняется на 85%.
struct GameMenu {
    enum Item { resume, closeGame, liveArea, itemCount };
    static constexpr Uint8 shade = 217; // 85% от 255.
    static constexpr int coverSize = 128, itemW = 320, itemH = 46, itemGap = 6;

    static const char *label(int item) {
        static const char *ru[] = {"Продолжить", "Закрыть игру", "LiveArea"};
        static const char *en[] = {"Resume", "Close game", "LiveArea"};
        return (russianUi ? ru : en)[item];
    }

    static void centered(int y, const std::string &value, int size, SDL_Color color,
                         bool heavy = false) {
        text((screenWidth - textWidth(value, size)) / 2, y, value, size, color, heavy);
    }

    static void draw(const std::string &title, SDL_Texture *cover, int selected) {
        rect(0, 0, screenWidth, screenHeight, {0, 0, 0, shade});
        const SDL_Rect box{(screenWidth - coverSize) / 2, 72, coverSize, coverSize};
        if (cover)
            SDL_RenderCopy(renderer, cover, nullptr, &box);
        else
            rect(box.x, box.y, box.w, box.h, {40, 52, 64, 255});
        centered(218, fitTextToWidth(title, 24, 760), 24, {245, 249, 252, 255}, true);

        const int x = (screenWidth - itemW) / 2;
        for (int i = 0; i < itemCount; ++i) {
            const int y = 284 + i * (itemH + itemGap);
            const bool active = i == selected;
            if (active)
                roundRect(x, y, itemW, itemH, itemH / 2, {211, 228, 239, 58});
            centered(y + itemH / 2 - (int)std::round(32.f * 18 / 58.f), label(i), 18,
                     {244, 249, 252, (Uint8)(active ? 255 : 180)}, active);
        }
        // Игра закрывается сразу, поэтому предупреждаем до нажатия.
        if (selected == closeGame)
            centered(450, russianUi ? "Несохраненный прогресс будет потерян"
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
