// Картинки меню поверх игры и их наложение на кадр. Без системных вызовов: Horizon готовит
// картинки, модуль ядра рисует, а на Маке тот же код показывает ./menu_preview.sh.
#ifndef HORIZON_MENU_H
#define HORIZON_MENU_H
#include <stdint.h>
#include "clock.h"

enum {
    menuMagic = 0x364E4D48, // HMN6
    menuWidth = 960,
    menuHeight = 544,
    menuArtLimit = 384 * 1024,
    menuKeep = 38, // 15% яркости от 256: игра затемнена на 85%.
    // Часть экрана, которая меняется при выборе пункта.
    menuPanelX = 310, menuPanelY = 274, menuPanelW = 340, menuPanelH = 190,
    menuItemY = 280, menuItemStep = 52,
    menuPlacesLimit = 80,
    menuLoadTitles = 12 // Названия загрузок, остальные показываем без названия.
};

enum MenuSpriteId {
    menuCover, menuTitle, menuHints,
    menuPlayPrefix, menuPlayLess, menuPlayHours, menuPlayMinutes,
    // Тег загрузки: подложка со значком растягивается по середине под длину строки.
    menuLoadPill, menuLoadGap, menuLoadPercent, menuLoadLess, menuLoadHours, menuLoadMinutes,
    menuBattery, menuNoBattery, menuPlane, menuColon,
    menuWifi,                         // 4 уровня сигнала.
    menuDigitClock = menuWifi + 4,    // По 10 цифр.
    menuDigitPlay = menuDigitClock + 10,
    menuDigitBattery = menuDigitPlay + 10,
    menuDigitLoad = menuDigitBattery + 10,
    menuLoadTitle = menuDigitLoad + 10,
    // Нижние углы: средний FPS слева, частота процессора справа.
    menuFpsPill = menuLoadTitle + menuLoadTitles, menuFps, menuCpuPill, menuMhz, menuDigitInfo,
    menuPoint = menuDigitInfo + 10, // Запятая дробного числа.
    menuInfoGap, menuInfoSpace, menuInfoPercent, // Нагрузка ядер после частоты.
    // Пункты. Подложка ставится под выбранный, надписи есть обычные и выбранные.
    menuItemPill, menuWarning, menuArrowLeft, menuArrowRight,
    menuResumeText, menuCloseText = menuResumeText + 2, menuClockText = menuCloseText + 2,
    menuSpriteCount = menuClockText + 2 * gameClockModes
};

enum { menuResume, menuClock, menuClose, menuItems };

typedef struct {
    int16_t x, y, w, h; // Место на экране 960x544; у цифр x не используется.
    uint16_t advance;
    uint16_t colored;   // 1: ARGB по 4 байта, 0: только прозрачность белого.
    uint32_t offset;
} MenuSprite;

typedef struct {
    uint32_t magic, size;
    char game[12];
    MenuSprite sprites[menuSpriteCount];
} MenuArt;

typedef struct {
    int hour, minute, battery, wifi, plane, played; // wifi 0..4, played в минутах.
    // Загрузка: номер названия или -1, если ничего не качается. Процент и минуты: -1, если неизвестны.
    int load, percent, left;
    int coresKnown, cores[4]; // Нагрузка ядер в процентах.
    int fps, mhz; // Заполняет модуль ядра, 0: неизвестно. FPS в сотых.
} MenuStatus;

// Средний FPS за последние секунды игры. Перерывы (меню, сон, свернутая игра) не считаются.
enum { menuFpsParts = 10, menuFpsPartUs = 1000000, menuFpsGapUs = 1500000 };
typedef struct {
    int64_t last, from;
    uint32_t frames[menuFpsParts], time[menuFpsParts]; // Время в микросекундах.
    uint32_t mhz[menuFpsParts], mhzSum; // Частота процессора: средняя за часть и сумма МГц на время.
    uint32_t count, next;
} MenuFps;

static inline void menuFpsFrame(MenuFps *f, int64_t now, int mhz) {
    if (!f->last || now < f->last || now - f->last > menuFpsGapUs) {
        f->from = now;
        f->count = f->mhzSum = 0;
    } else {
        f->count++;
        f->mhzSum += (uint32_t)mhz * (uint32_t)(now - f->last) / 100;
        if (now - f->from >= menuFpsPartUs) {
            f->frames[f->next] = f->count;
            f->time[f->next] = (uint32_t)(now - f->from);
            f->mhz[f->next] = f->mhzSum / (f->time[f->next] / 100);
            f->next = (f->next + 1) % menuFpsParts;
            f->from = now;
            f->count = f->mhzSum = 0;
        }
    }
    f->last = now;
}

// В сотых долях кадра в секунду.
static inline int menuFpsAverage(const MenuFps *f) {
    uint32_t frames = 0, us = 0;
    for (int i = 0; i < menuFpsParts; i++) {
        frames += f->frames[i];
        us += f->time[i];
    }
    const uint32_t ms = us / 1000;
    return ms ? (int)((frames * 100000 + ms / 2) / ms) : 0;
}

// Средняя частота процессора за то же время, что и FPS.
static inline int menuMhzAverage(const MenuFps *f) {
    uint32_t sum = 0, ms = 0;
    for (int i = 0; i < menuFpsParts; i++) {
        sum += f->mhz[i] * (f->time[i] / 1000);
        ms += f->time[i] / 1000;
    }
    return ms ? (int)((sum + ms / 2) / ms) : 0;
}

typedef struct {
    const MenuSprite *sprite;
    int x, y, stretch; // stretch: на сколько точек раздвинуть середину.
} MenuPlace;

typedef struct {
    MenuPlace items[menuPlacesLimit];
    int count;
} MenuPlaces;

// Файл лежит на карте памяти, поэтому все смещения проверяем до первого обращения.
static inline int menuArtValid(const MenuArt *art, uint32_t size) {
    if (size < sizeof *art || size > menuArtLimit || art->magic != menuMagic || art->size != size)
        return 0;
    for (int i = 0; i < menuSpriteCount; i++) {
        const MenuSprite *s = &art->sprites[i];
        if (s->w < 0 || s->h < 0 || s->w > menuWidth || s->h > menuHeight || s->x < 0 || s->y < 0 ||
            s->x > menuWidth || s->y > menuHeight || s->advance > menuWidth || s->colored > 1)
            return 0;
        const uint32_t bytes = (uint32_t)s->w * (uint32_t)s->h * (s->colored ? 4u : 1u);
        if (s->offset > size || bytes > size - s->offset || (s->colored && s->offset % 4))
            return 0;
    }
    return 1;
}

static inline void menuPut(MenuPlaces *p, const MenuArt *art, int id, int x) {
    const MenuSprite *s = &art->sprites[id];
    if (p->count >= menuPlacesLimit || !s->w || !s->h)
        return;
    MenuPlace *item = &p->items[p->count++];
    item->sprite = s;
    item->x = x;
    item->y = s->y;
    item->stretch = 0;
}

static inline int menuNumber(MenuPlaces *p, const MenuArt *art, int digits, int value, int width, int x) {
    int parts[3], count = 0;
    do {
        parts[count++] = value % 10;
        value /= 10;
    } while (count < 3 && (value || count < width));
    while (count--) {
        if (p)
            menuPut(p, art, digits + parts[count], x);
        x += art->sprites[digits + parts[count]].advance;
    }
    return x;
}

// Промежуток времени: «меньше минуты», «5 мин», «1 ч 5 мин».
static inline int menuDuration(MenuPlaces *p, const MenuArt *art, int digits, int less, int minutes,
                               int x) {
    const int parts[][2] = {{minutes / 60, less + 1}, {minutes % 60, less + 2}};
    if (!minutes) {
        if (p)
            menuPut(p, art, less, x);
        return x + art->sprites[less].advance;
    }
    for (int i = 0; i < 2; i++) {
        if (!parts[i][0])
            continue;
        x = menuNumber(p, art, digits, parts[i][0], 1, x);
        if (p)
            menuPut(p, art, parts[i][1], x);
        x += art->sprites[parts[i][1]].advance;
    }
    return x;
}

static inline int menuWord(MenuPlaces *p, const MenuArt *art, int id, int x) {
    menuPut(p, art, id, x);
    return x + art->sprites[id].advance;
}

static inline int menuClamp(int value, int low, int high) {
    return value < low ? low : value > high ? high : value;
}

// Число в сотых: целая часть, запятая и всегда два знака, чтобы ширина не прыгала.
static inline int menuFraction(MenuPlaces *p, const MenuArt *art, int digits, int value, int x) {
    x = menuNumber(p, art, digits, value / 100, 1, x);
    if (p)
        menuPut(p, art, menuPoint, x);
    return menuNumber(p, art, digits, value % 100, 2, x + art->sprites[menuPoint].advance);
}

// Тег в нижнем углу: подложка, число и единица. Прижат к left или, если задан, к right.
static inline void menuTag(MenuPlaces *p, const MenuArt *art, int pill, int unit, int value, int hundredths,
                           int left, int right) {
    const MenuSprite *s = &art->sprites[pill];
    const int width = s->advance +
                      (hundredths ? menuFraction(0, art, menuDigitInfo, value, 0)
                                  : menuNumber(0, art, menuDigitInfo, value, 1, 0)) +
                      art->sprites[unit].advance + 12;
    const int x = right ? right - width : left, place = p->count;
    menuPut(p, art, pill, x);
    if (place < p->count)
        p->items[place].stretch = menuClamp(width - s->w, 0, menuWidth);
    menuPut(p, art, unit,
            hundredths ? menuFraction(p, art, menuDigitInfo, value, x + s->advance)
                       : menuNumber(p, art, menuDigitInfo, value, 1, x + s->advance));
}

// Нагрузка ядер: " · 95 40 20 10%". Без p только измеряет.
static inline int menuCores(MenuPlaces *p, const MenuArt *art, const MenuStatus *status, int x) {
    if (!status->coresKnown)
        return x;
    for (int i = 0; i < 4; i++) {
        const int gap = i ? menuInfoSpace : menuInfoGap;
        x = p ? menuWord(p, art, gap, x) : x + art->sprites[gap].advance;
        x = menuNumber(p, art, menuDigitInfo, menuClamp(status->cores[i], 0, 100), 1, x);
    }
    return p ? menuWord(p, art, menuInfoPercent, x) : x + art->sprites[menuInfoPercent].advance;
}

// Раскладывает все, кроме пунктов.
static inline void menuLayout(MenuPlaces *p, const MenuArt *art, const MenuStatus *status) {
    static const int plain[] = {menuCover, menuTitle, menuHints, menuBattery};
    const MenuSprite *s = art->sprites;
    p->count = 0;
    for (unsigned i = 0; i < sizeof plain / sizeof *plain; i++)
        menuPut(p, art, plain[i], s[plain[i]].x);
    const int played = menuClamp(status->played, 0, 999 * 60);
    const int playedWidth = s[menuPlayPrefix].advance +
                            menuDuration(0, art, menuDigitPlay, menuPlayLess, played, 0);
    menuDuration(p, art, menuDigitPlay, menuPlayLess, played,
                 menuWord(p, art, menuPlayPrefix, (menuWidth - playedWidth) / 2));
    if (status->load >= 0 && s[menuLoadPill].w) {
        const MenuSprite *pill = &s[menuLoadPill];
        const int place = p->count;
        menuPut(p, art, menuLoadPill, pill->x);
        int at = pill->x + pill->advance, parts = 0;
        if (status->load < menuLoadTitles && s[menuLoadTitle + status->load].w)
            at = menuWord(p, art, menuLoadTitle + status->load, at), parts++;
        if (status->percent >= 0) {
            if (parts++)
                at = menuWord(p, art, menuLoadGap, at);
            at = menuNumber(p, art, menuDigitLoad, menuClamp(status->percent, 0, 100), 1, at);
            at = menuWord(p, art, menuLoadPercent, at);
        }
        if (status->left >= 0) {
            if (parts)
                at = menuWord(p, art, menuLoadGap, at);
            at = menuDuration(p, art, menuDigitLoad, menuLoadLess,
                              menuClamp(status->left, 0, 99 * 60), at);
        }
        if (place < p->count)
            p->items[place].stretch = menuClamp(at + 14 - pill->x - pill->w, 0, menuWidth);
    }
    // Заряд по центру значка шириной 44.
    if (status->battery < 0) {
        menuPut(p, art, menuNoBattery, s[menuNoBattery].x);
    } else {
        const int battery = menuClamp(status->battery, 0, 100);
        menuNumber(p, art, menuDigitBattery, battery, 1,
                   863 + (44 - menuNumber(0, art, menuDigitBattery, battery, 1, 0)) / 2);
    }
    const int hour = menuClamp(status->hour, 0, 23), minute = menuClamp(status->minute, 0, 59);
    const int width = menuNumber(0, art, menuDigitClock, hour, 2, 0) + s[menuColon].advance +
                      menuNumber(0, art, menuDigitClock, minute, 2, 0);
    int x = menuNumber(p, art, menuDigitClock, hour, 2, 847 - width);
    menuPut(p, art, menuColon, x);
    menuNumber(p, art, menuDigitClock, minute, 2, x + s[menuColon].advance);
    if (status->plane)
        menuPut(p, art, menuPlane, s[menuPlane].x);
    else if (status->wifi > 0)
        menuPut(p, art, menuWifi + menuClamp(status->wifi, 1, 4) - 1, s[menuWifi].x);
    if (status->fps > 0)
        menuTag(p, art, menuFpsPill, menuFps, menuClamp(status->fps, 1, 99999), 1, 50, 0);
    if (status->mhz > 0) { // Правый край вровень с батареей.
        const int width = menuCores(0, art, status, 0), place = p->count;
        menuTag(p, art, menuCpuPill, menuMhz, menuClamp(status->mhz, 1, 999), 0, 0, 910 - width);
        if (place < p->count)
            p->items[place].stretch += width;
        menuCores(p, art, status, 910 - 12 - width);
    }
}

// clock - выбранная частота в игре, значения из clock.h.
static inline void menuPanel(MenuPlaces *p, const MenuArt *art, int selected, int clock) {
    const int texts[menuItems] = {menuResumeText,
                                  menuClockText + 2 * menuClamp(clock, 0, gameClockModes - 1),
                                  menuCloseText};
    p->count = 0;
    const int pill = p->count;
    menuPut(p, art, menuItemPill, art->sprites[menuItemPill].x);
    if (pill < p->count)
        p->items[pill].y += selected * menuItemStep;
    for (int i = 0; i < menuItems; i++)
        menuPut(p, art, texts[i] + (i == selected), art->sprites[texts[i] + (i == selected)].x);
    if (selected == menuClock) {
        menuPut(p, art, menuArrowLeft, art->sprites[menuArrowLeft].x);
        menuPut(p, art, menuArrowRight, art->sprites[menuArrowRight].x);
    }
    // Игра закрывается сразу, поэтому предупреждаем до нажатия.
    if (selected == menuClose)
        menuPut(p, art, menuWarning, art->sprites[menuWarning].x);
}

static inline void menuDim(uint32_t *row, int count) {
    for (int i = 0; i < count; i++) {
        const uint32_t c = row[i];
        row[i] = 0xFF000000u | (((c & 0xFF00FFu) * menuKeep >> 8) & 0xFF00FFu) |
                 (((c & 0xFF00u) * menuKeep >> 8) & 0xFF00u);
    }
}

// Добавляет точку картинки с весом до 65536. Цвета сразу умножены на прозрачность.
static inline void menuSample(const uint8_t *data, const MenuSprite *s, int x, int y, uint32_t weight,
                       uint32_t *sum) {
    if (!weight || x < 0 || y < 0 || x >= s->w || y >= s->h)
        return;
    if (s->colored) {
        const uint32_t c = ((const uint32_t *)data)[y * s->w + x];
        const uint32_t a = (c >> 24) * weight >> 8;
        sum[0] += a;
        sum[1] += (c >> 16 & 255) * a >> 8;
        sum[2] += (c >> 8 & 255) * a >> 8;
        sum[3] += (c & 255) * a >> 8;
    } else {
        const uint32_t a = data[y * s->w + x] * weight >> 8;
        sum[0] += a;
        sum[1] += 244 * a >> 8;
        sum[2] += 249 * a >> 8;
        sum[3] += 252 * a >> 8;
    }
}

// Накладывает картинки на строку y кадра w x h. row начинается с точки x0, порядок байтов R, G, B, A.
static inline void menuBlendRow(const MenuArt *art, const MenuPlaces *p, int w, int h, int y, int x0,
                         int count, uint32_t *row) {
    // Координаты в 1/256 точки экрана 960x544.
    const int vy = (2 * y + 1) * menuHeight * 128 / h - 128;
    for (int i = 0; i < p->count; i++) {
        const MenuPlace *place = &p->items[i];
        const MenuSprite *s = place->sprite;
        const int v = vy - place->y * 256;
        if (v <= -256 || v >= s->h * 256)
            continue;
        const uint8_t *data = (const uint8_t *)art + s->offset;
        int from = (place->x - 1) * w / menuWidth - 1, to = (place->x + s->w + place->stretch + 1) * w / menuWidth + 2;
        from = from < x0 ? x0 : from;
        to = to > x0 + count ? x0 + count : to;
        const int sy = v >> 8, fy = v & 255;
        for (int x = from; x < to; x++) {
            int u = (2 * x + 1) * menuWidth * 128 / w - 128 - place->x * 256;
            const int middle = s->w * 128;
            if (place->stretch && u > middle)
                u = u - place->stretch * 256 > middle ? u - place->stretch * 256 : middle;
            if (u <= -256 || u >= s->w * 256)
                continue;
            const int sx = u >> 8, fx = u & 255;
            uint32_t sum[4] = {0, 0, 0, 0}; // Прозрачность до 65280, затем цвета.
            menuSample(data, s, sx, sy, (uint32_t)((256 - fx) * (256 - fy)), sum);
            menuSample(data, s, sx + 1, sy, (uint32_t)(fx * (256 - fy)), sum);
            menuSample(data, s, sx, sy + 1, (uint32_t)((256 - fx) * fy), sum);
            menuSample(data, s, sx + 1, sy + 1, (uint32_t)(fx * fy), sum);
            if (!sum[0])
                continue;
            const uint32_t keep = 65280 - sum[0], c = row[x - x0];
            const uint32_t r = (sum[1] * 256 + (c & 255) * keep) / 65280,
                           g = (sum[2] * 256 + (c >> 8 & 255) * keep) / 65280,
                           b = (sum[3] * 256 + (c >> 16 & 255) * keep) / 65280;
            row[x - x0] = 0xFF000000u | (b > 255 ? 255 : b) << 16 | (g > 255 ? 255 : g) << 8 |
                          (r > 255 ? 255 : r);
        }
    }
}

typedef struct {
    int x, y, w, h;
} MenuArea;

// Место пунктов в кадре w x h.
static inline MenuArea menuPanelArea(int w, int h) {
    MenuArea a;
    a.x = menuPanelX * w / menuWidth;
    a.y = menuPanelY * h / menuHeight;
    a.w = (menuPanelX + menuPanelW) * w / menuWidth - a.x;
    a.h = (menuPanelY + menuPanelH) * h / menuHeight - a.y;
    return a;
}
#endif
