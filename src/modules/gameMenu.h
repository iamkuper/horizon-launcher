#pragma once

#include "../../plugin/cover/menu.h"

// Меню поверх игры: «Продолжить» и «Закрыть игру». Во время игры Horizon закрыт, поэтому перед
// запуском он готовит картинки с названием и обложкой, а показывает их плагин возврата.
struct GameMenu {
    static constexpr int coverSize = 104, coverRadius = 5, itemW = 320, itemH = 46;

    // Прозрачность символов атласа, 1024 точки в строке. Сохраняется при загрузке шрифта.
    static std::vector<uint8_t> &font() {
        static std::vector<uint8_t> alpha;
        return alpha;
    }
    static void keepFont(const uint8_t *rgba, int width, int height) {
        if (width != 1024 || height < 2000)
            return;
        font().resize((size_t)width * height);
        for (size_t i = 0; i < font().size(); ++i)
            font()[i] = (uint8_t)(rgba[i * 4 + 3] * rgba[i * 4 + 1] / 255);
    }

    // Область экрана, в которой хранится только прозрачность белого.
    struct Canvas {
        int x, y, w, h;
        std::vector<uint8_t> alpha;
        Canvas(int left, int top, int width, int height)
            : x(left), y(top), w(width), h(height), alpha((size_t)(width * height)) {}
        void put(int px, int py, float value) {
            px -= x;
            py -= y;
            if (px < 0 || py < 0 || px >= w || py >= h || value <= 0)
                return;
            uint8_t &a = alpha[(size_t)(py * w + px)];
            a = (uint8_t)std::round(a + (255 - a) * std::min(1.f, value));
        }
        // Уменьшает часть атласа усреднением по площади.
        void image(const SDL_Rect &src, const SDL_Rect &dst, float opacity) {
            const float stepX = (float)src.w / dst.w, stepY = (float)src.h / dst.h;
            for (int j = 0; j < dst.h; ++j)
                for (int i = 0; i < dst.w; ++i) {
                    const float left = i * stepX, right = left + stepX, top = j * stepY,
                                bottom = top + stepY;
                    float sum = 0, area = 0;
                    for (int sy = (int)top; sy < src.h && sy < bottom; ++sy)
                        for (int sx = (int)left; sx < src.w && sx < right; ++sx) {
                            const float weight =
                                (std::min(right, sx + 1.f) - std::max(left, (float)sx)) *
                                (std::min(bottom, sy + 1.f) - std::max(top, (float)sy));
                            sum += font()[(size_t)(src.y + sy) * 1024 + src.x + sx] * weight;
                            area += weight;
                        }
                    if (area > 0)
                        put(dst.x + i, dst.y + j, sum / area / 255.f * opacity);
                }
        }
        int text(int px, int py, const std::string &value, int size, int opacity,
                 bool heavy = false) {
            const char *p = value.c_str();
            while (*p) {
                const int g = glyph(nextChar(p));
                image({(g % 16) * 64, (g / 16) * 80 + (heavy ? 1120 : 0), 64, 80},
                      {px, py, size * 64 / 58, size * 80 / 58}, opacity / 255.f);
                px += (int)std::round(FONT_ADV[g] * size / 58.f);
            }
            return px;
        }
        void pill(int px, int py, int width, int height, int opacity) {
            const float r = height / 2.f;
            for (int j = 0; j < height; ++j)
                for (int i = 0; i < width; ++i) {
                    const float dx = std::max({r - i - .5f, i + .5f - (width - r), 0.f});
                    const float dy = j + .5f - r;
                    const float edge = r + .5f - std::sqrt(dx * dx + dy * dy);
                    put(px + i, py + j, std::clamp(edge, 0.f, 1.f) * opacity / 255.f);
                }
        }
    };

    static std::string duration(uint64_t seconds) {
        const uint64_t minutes = seconds / 60, hours = minutes / 60;
        if (!minutes)
            return russianUi ? "меньше минуты" : "less than a minute";
        const std::string m = russianUi ? " мин" : " min";
        if (!hours)
            return std::to_string(minutes) + m;
        return std::to_string(hours) + (russianUi ? " ч" : " h") +
               (minutes % 60 ? " " + std::to_string(minutes % 60) + m : "");
    }

    struct Builder {
        std::vector<uint8_t> data = std::vector<uint8_t>(sizeof(MenuArt));
        MenuArt &art() {
            return *(MenuArt *)data.data();
        }
        void add(int id, int x, int y, int w, int h, int advance, bool colored, const void *pixels) {
            while (data.size() % 4)
                data.push_back(0);
            const uint32_t offset = (uint32_t)data.size();
            const uint8_t *bytes = (const uint8_t *)pixels;
            data.insert(data.end(), bytes, bytes + (size_t)w * h * (colored ? 4 : 1));
            art().sprites[id] = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, (uint16_t)advance,
                                 (uint16_t)colored, offset};
        }
        void add(int id, const Canvas &c, int advance = 0) {
            add(id, c.x, c.y, c.w, c.h, advance, false, c.alpha.data());
        }
        // Кусок строки, который плагин ставит в нужное место сам.
        void word(int id, int y, const std::string &value, int size, int opacity) {
            const int width = measure(value, size);
            Canvas c(0, y, width + size / 4, size * 80 / 58);
            c.text(0, y, value, size, opacity);
            add(id, c, width);
        }
    };

    // В отличие от textWidth не переводит строку: слова с пробелами по краям нужны как есть.
    static int measure(const std::string &value, int size) {
        int width = 0;
        for (const char *p = value.c_str(); *p;)
            width += (int)std::round(FONT_ADV[glyph(nextChar(p))] * size / 58.f);
        return width;
    }

    // Собирает файл картинок. Пустой результат значит, что меню для игры не будет.
    static std::vector<uint8_t> build(const std::string &id, const std::string &title,
                                      SDL_Surface *cover,
                                      const std::vector<std::string> &downloads) {
        if (font().empty() || id.size() != 9) {
            SDL_FreeSurface(cover);
            return {};
        }
        Builder b;
        if (SDL_Surface *image = roundedCover(cover)) {
            if (image->pitch == coverSize * 4)
                b.add(menuCover, (screenWidth - coverSize) / 2, 84, coverSize, coverSize, 0, true,
                      image->pixels);
            SDL_FreeSurface(image);
        }
        {
            const std::string line = fitTextToWidth(title, 24, 760);
            const int width = measure(line, 24);
            Canvas c((screenWidth - width) / 2, 202, width + 6, 34);
            c.text(c.x, c.y, line, 24, 255, true);
            b.add(menuTitle, c);
        }
        {
            Canvas pill((screenWidth - itemW) / 2, menuItemY, itemW, itemH);
            pill.pill(pill.x, pill.y, itemW, itemH, 58);
            b.add(menuItemPill, pill);
            // Обычная и выбранная надпись по центру строки.
            auto item = [&](int id, int row, const std::string &label) {
                for (int active = 0; active < 2; ++active) {
                    const int width = measure(label, 18);
                    Canvas c((screenWidth - width) / 2 - 2,
                             menuItemY + row * menuItemStep + itemH / 2 -
                                 (int)std::round(32.f * 18 / 58.f),
                             width + 8, 26);
                    c.text(c.x + 2, c.y, label, 18, active ? 255 : 180, active);
                    b.add(id + active, c);
                }
            };
            item(menuResumeText, menuResume, russianUi ? "Продолжить" : "Resume");
            item(menuCloseText, menuClose, russianUi ? "Закрыть игру" : "Close game");
            const char *clocks[][2] = {{"Частота: выкл.", "Clock: off"},
                                       {"Частота: 60 FPS", "Clock: 60 FPS"},
                                       {"Частота: 30 FPS", "Clock: 30 FPS"},
                                       {"Частота: 500 МГц", "Clock: 500 MHz"},
                                       {"Частота: 444 МГц", "Clock: 444 MHz"}};
            static_assert(sizeof clocks / sizeof *clocks == gameClockModes);
            for (int i = 0; i < gameClockModes; ++i)
                item(menuClockText + 2 * i, menuClock, clocks[i][russianUi ? 0 : 1]);
            // Стрелки по краям выбранной строки: значение меняют влево и вправо.
            for (int right = 0; right < 2; ++right) {
                const int w = 7, h = 12;
                Canvas c(screenWidth / 2 + (right ? itemW / 2 - 22 - w : -itemW / 2 + 22),
                         menuItemY + menuClock * menuItemStep + (itemH - h) / 2, w, h);
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x) {
                        const float edge = std::fabs(y + .5f - h / 2.f) * w / (h / 2.f);
                        c.put(c.x + (right ? w - 1 - x : x), c.y + y,
                              std::clamp(x + 1.f - edge, 0.f, 1.f) * 230 / 255.f);
                    }
                b.add(right ? menuArrowRight : menuArrowLeft, c);
            }
            const std::string warning = russianUi ? "Несохраненный прогресс будет потерян"
                                                  : "Unsaved progress will be lost";
            Canvas c((screenWidth - measure(warning, 14)) / 2, 438, measure(warning, 14) + 6, 20);
            c.text(c.x, c.y, warning, 14, 190);
            b.add(menuWarning, c);
        }
        {
            const std::string choose = russianUi ? "Выбрать" : "Select",
                              back = russianUi ? "Вернуться в игру" : "Back to game";
            const int first = measure(choose, 15), width = 25 + first + 28 + 25 + measure(back, 15);
            const int labelY = 501 + 9 - (int)std::round(32.f * 15 / 58.f);
            Canvas c((screenWidth - width) / 2, 498, width + 4, 26);
            auto hint = [&](int x, int icon, const std::string &label) {
                c.image({icon * 18, 1000, 18, 18}, {x, 501, 18, 18}, 220 / 255.f);
                c.text(x + 25, labelY, label, 15, 220);
            };
            hint(c.x, 0, choose);
            hint(c.x + 25 + first + 28, 4, back);
            b.add(menuHints, c);
        }
        if (!downloads.empty()) {
            // Тег загрузки плагин собирает сам: процент и время меняются во время игры.
            const int icon = 14, lead = 12 + icon + 6, h = 28, size = 13;
            Canvas c(50, 26, 2 * (lead + 2), h);
            c.pill(c.x, c.y, c.w, h, 46);
            c.image({864, 1040, 18, 18}, {c.x + 12, c.y + (h - icon) / 2, icon, icon}, 230 / 255.f);
            b.add(menuLoadPill, c, lead);
            const int y = c.y + h / 2 - (int)std::round(32.f * size / 58.f);
            b.word(menuLoadGap, y, " · ", size, 230);
            b.word(menuLoadPercent, y, "%", size, 230);
            b.word(menuLoadLess, y, duration(0), size, 230);
            b.word(menuLoadHours, y, russianUi ? " ч " : " h ", size, 230);
            b.word(menuLoadMinutes, y, russianUi ? " мин" : " min", size, 230);
            for (int i = 0; i < 10; ++i)
                b.word(menuDigitLoad + i, y, std::string(1, (char)('0' + i)), size, 230);
            for (int i = 0; i < std::min((int)downloads.size(), (int)menuLoadTitles); ++i)
                b.word(menuLoadTitle + i, y, fitTextToWidth(downloads[i], size, 200), size, 230);
        }
        b.word(menuPlayPrefix, 238, russianUi ? "Время в игре: " : "Playing for ", 15, 190);
        b.word(menuPlayLess, 238, duration(0), 15, 190);
        b.word(menuPlayHours, 238, russianUi ? " ч " : " h ", 15, 190);
        b.word(menuPlayMinutes, 238, russianUi ? " мин" : " min", 15, 190);
        {
            // Теги в нижних углах такие же, как тег загрузки, и по центру вровень с подсказками.
            const int top = 496, h = 28, icon = 14, size = 13, lead = 12 + icon + 6;
            const int y = top + h / 2 - (int)std::round(32.f * size / 58.f);
            Canvas fps(0, top, h, h);
            fps.pill(0, top, h, h, 46);
            b.add(menuFpsPill, fps, 12);
            Canvas cpu(0, top, 2 * (lead + 2), h);
            cpu.pill(0, top, cpu.w, h, 46);
            // Значок процессора: корпус с кристаллом и по два вывода с каждой стороны.
            for (int j = 0; j < icon; ++j)
                for (int i = 0; i < icon; ++i) {
                    const int edge = std::min({i, j, icon - 1 - i, icon - 1 - j});
                    const bool pin = edge < 2 && (i == 4 || i == 9 || j == 4 || j == 9);
                    if (pin || edge == 2 || edge >= 5)
                        cpu.put(12 + i, top + (h - icon) / 2 + j, 230 / 255.f);
                }
            b.add(menuCpuPill, cpu, lead);
            b.word(menuFps, y, " FPS", size, 230);
            b.word(menuMhz, y, russianUi ? " МГц" : " MHz", size, 230);
            for (int i = 0; i < 10; ++i)
                b.word(menuDigitInfo + i, y, std::string(1, (char)('0' + i)), size, 230);
            b.word(menuPoint, y, russianUi ? "," : ".", size, 230);
            b.word(menuInfoGap, y, " · ", size, 230);
            b.word(menuInfoSpace, y, "  ", size, 230);
            b.word(menuInfoPercent, y, "%", size, 230);
        }
        b.word(menuColon, 29, ":", 20, 230);
        {
            Canvas c(863, 29, 47, 21);
            c.image({800, 1040, 47, 21}, {863, 29, 47, 21}, 230 / 255.f);
            b.add(menuBattery, c);
        }
        const int batteryY = 29 + 21 / 2 - (int)std::round(32.f * 11 / 58.f);
        auto batteryGlyph = [&](Canvas &c, int x, int index) {
            c.image({index * 64, 1040, 64, 80}, {x, batteryY, 11 * 64 / 58, 11 * 80 / 58},
                    230 / 255.f);
        };
        for (int i = 0; i < 10; ++i) {
            const std::string digit(1, (char)('0' + i));
            b.word(menuDigitClock + i, 29, digit, 20, 230);
            b.word(menuDigitPlay + i, 238, digit, 15, 190);
            Canvas c(0, batteryY, 12, 15);
            batteryGlyph(c, 0, i);
            b.add(menuDigitBattery + i, c, boldWidth(digit, 11));
        }
        {
            // Заряд неизвестен: два прочерка.
            const int dash = boldWidth("-", 11);
            Canvas c(863 + (44 - 2 * dash) / 2, batteryY, dash + 12, 15);
            batteryGlyph(c, c.x, 11);
            batteryGlyph(c, c.x + dash, 11);
            b.add(menuNoBattery, c);
        }
        const int nx = 847 - measure("00:00", 20) - 34, ny = 33;
        for (int bars = 1; bars <= 4; ++bars) {
            Canvas c(nx, ny, 18, 16);
            for (int i = 0; i < 4; ++i)
                for (int y = 16 - (i + 1) * 4; y < 16; ++y)
                    for (int x = 0; x < 3; ++x)
                        c.put(nx + i * 5 + x, ny + y, (i < bars ? 230 : 55) / 255.f);
            b.add(menuWifi + bars - 1, c);
        }
        {
            Canvas c(nx - 1, ny - 4, PlaneIcon::size, PlaneIcon::size);
            for (size_t i = 0; i < c.alpha.size(); ++i)
                c.alpha[i] = (uint8_t)(PlaneIcon::alpha()[i] * 230 / 255);
            b.add(menuPlane, c);
        }
        MenuArt &art = b.art();
        art.magic = menuMagic;
        art.size = (uint32_t)b.data.size();
        std::memcpy(art.game, id.c_str(), 10);
        return menuArtValid(&art, art.size) ? std::move(b.data) : std::vector<uint8_t>{};
    }

    // Приводит обложку к размеру меню и делает углы прозрачными со сглаживанием.
    // Забирает исходную картинку.
    static SDL_Surface *roundedCover(SDL_Surface *source) {
        if (!source)
            return nullptr;
        SDL_Surface *full = SDL_ConvertSurfaceFormat(source, SDL_PIXELFORMAT_ARGB8888, 0);
        SDL_FreeSurface(source);
        SDL_Surface *image = SDL_CreateRGBSurfaceWithFormat(0, coverSize, coverSize, 32,
                                                            SDL_PIXELFORMAT_ARGB8888);
        if (full && image)
            SDL_SoftStretchLinear(full, nullptr, image, nullptr);
        SDL_FreeSurface(full);
        if (!image)
            return nullptr;
        const float radius = coverRadius;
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
        return image;
    }
};
