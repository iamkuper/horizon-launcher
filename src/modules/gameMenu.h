#pragma once

// Меню поверх игры: «Продолжить» и «Закрыть игру».
// Рисуется поверх последнего кадра игры, который затемняется на 85%.
struct GameMenu {
    enum Item { resume, closeGame, itemCount };
    static constexpr Uint8 shade = 217; // 85% от 255.
    static constexpr int coverSize = 128, coverRadius = 5, itemW = 320, itemH = 46, itemGap = 6;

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

    // Делает углы обложки прозрачными со сглаживанием. Забирает исходную картинку.
    static SDL_Surface *roundedCover(SDL_Surface *source) {
        if (!source)
            return nullptr;
        SDL_Surface *image = SDL_ConvertSurfaceFormat(source, SDL_PIXELFORMAT_ARGB8888, 0);
        SDL_FreeSurface(source);
        if (!image)
            return nullptr;
        const float radius = coverRadius * image->w / (float)coverSize;
        const int corner = (int)std::ceil(radius);
        auto fade = [&](int x, int y, float coverage) {
            Uint32 &pixel = *(Uint32 *)((Uint8 *)image->pixels + y * image->pitch + x * 4);
            pixel = (pixel & 0xFFFFFFu) | ((Uint32)std::round((pixel >> 24) * coverage) << 24);
        };
        for (int y = 0; y < corner; ++y)
            for (int x = 0; x < corner; ++x) {
                const float dx = std::max(0.f, radius - x - .5f), dy = std::max(0.f, radius - y - .5f);
                const float coverage =
                    std::clamp(radius + .5f - std::sqrt(dx * dx + dy * dy), 0.f, 1.f);
                const int right = image->w - 1 - x, bottom = image->h - 1 - y;
                fade(x, y, coverage);
                fade(right, y, coverage);
                fade(x, bottom, coverage);
                fade(right, bottom, coverage);
            }
        SDL_SetSurfaceBlendMode(image, SDL_BLENDMODE_BLEND);
        return image;
    }

    static void drawDownload(const Download &item) {
        if (item.title.empty())
            return;
        // Одна строка в теге: название, процент и оставшееся время.
        std::string tail;
        if (item.total)
            tail += " · " +
                    std::to_string(std::min<uint64_t>(100, item.received * 100 / item.total)) + "%";
        if (item.total > item.received && item.bytesPerSecond >= 1)
            tail += " · " +
                    duration((uint64_t)((item.total - item.received) / item.bytesPerSecond));
        const std::string line = fitTextToWidth(item.title, 13, 200) + tail;
        const int x = 50, y = 26, h = 28;
        const int icon = 14, lead = 12 + icon + 6;
        roundRect(x, y, lead + textWidth(line, 13) + 14, h, h / 2, {211, 228, 239, 46});
        // Значок загрузки из атласа шрифта.
        const SDL_Rect src{864, 1040, 18, 18}, dst{x + 12, y + (h - icon) / 2, icon, icon};
        SDL_SetTextureColorMod(fontTex, 242, 246, 250);
        SDL_SetTextureAlphaMod(fontTex, 230);
        SDL_RenderCopy(renderer, fontTex, &src, &dst);
        text(x + lead, y + h / 2 - (int)std::round(32.f * 13 / 58.f), line, 13,
             {242, 246, 250, 230});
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
            roundRect(box.x, box.y, box.w, box.h, coverRadius, {40, 52, 64, 255});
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
