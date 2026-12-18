// Проверка отрисовки меню: cc -fsanitize=address,undefined tests/menu_draw.c -o build/menu_draw && build/menu_draw
#include "../plugin/cover/menu.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static MenuArt *make(uint32_t *size) {
    MenuArt *art = calloc(1, menuArtLimit);
    uint32_t at = sizeof *art;
    for (int i = 0; i < menuSpriteCount; i++) {
        MenuSprite *s = &art->sprites[i];
        s->x = 100 + i * 7 % 800;
        s->y = 20 + i * 9 % 480;
        s->w = s->h = 20;
        s->advance = 12;
        s->colored = i == menuCover;
        if (i >= menuItemPill) { // Пункты лежат внутри своей области.
            s->x = menuPanelX + 10 + i, s->y = menuPanelY + 10 + i % 40;
        }
        s->offset = at;
        const uint32_t bytes = s->w * s->h * (s->colored ? 4 : 1);
        for (uint32_t j = 0; j < bytes; j++)
            ((uint8_t *)art)[at + j] = rand();
        at += bytes;
    }
    art->magic = menuMagic;
    art->size = *size = at;
    return art;
}

int main(void) {
    // 30 кадров в секунду, затем час в меню и 60 кадров: перерыв на среднее не влияет.
    MenuFps fps = {0};
    int64_t now = 5000000;
    assert(!menuFpsAverage(&fps));
    for (int i = 0; i < 150; i++)
        menuFpsFrame(&fps, now += 33333, 500);
    assert(menuFpsAverage(&fps) == 3000);
    assert(menuMhzAverage(&fps) == 500);
    now += 3600000000ll;
    for (int i = 0; i < 1200; i++)
        menuFpsFrame(&fps, now += 16667, 333);
    assert(menuFpsAverage(&fps) == 6000);
    assert(menuMhzAverage(&fps) == 333);
    // Пять секунд на другой частоте из десяти дают середину.
    for (int i = 0; i < 305; i++)
        menuFpsFrame(&fps, now += 16667, 444);
    assert(menuMhzAverage(&fps) > 380 && menuMhzAverage(&fps) < 397);
    uint32_t size;
    MenuArt *art = make(&size);
    assert(menuArtValid(art, size));
    assert(!menuArtValid(art, size - 1) && !menuArtValid(art, 10));
    // Испорченный файл либо отвергается, либо рисуется без выхода за границы (следит ASAN).
    const int sizes[][2] = {{960, 544}, {720, 408}, {640, 368}, {480, 272}, {320, 180}, {333, 201}};
    for (int round = 0; round < 60; round++) {
        MenuArt *copy = malloc(size);
        memcpy(copy, art, size);
        for (int i = 0; round && i < 3; i++)
            ((uint8_t *)copy)[rand() % sizeof *copy] = rand();
        if (menuArtValid(copy, size)) {
            const int w = sizes[round % 6][0], h = sizes[round % 6][1];
            const MenuStatus status = {rand() % 40 - 5, rand() % 90 - 9, rand() % 130 - 9,
                                       rand() % 8 - 2,  rand() % 2,      rand() % 90000 - 50,
                                       rand() % 20 - 3, rand() % 130 - 9, rand() % 9000 - 9,
                                       rand() % 2,
                                       {rand() % 130 - 9, rand() % 130 - 9, 100, rand() % 130 - 9},
                                       rand() % 1200 - 9, rand() % 1200 - 9};
            MenuPlaces places, panel;
            menuLayout(&places, copy, &status);
            menuPanel(&panel, copy, round % menuItems, rand() % 9 - 2);
            const MenuArea area = menuPanelArea(w, h);
            assert(area.x >= 0 && area.y >= 0 && area.x + area.w <= w && area.y + area.h <= h);
            assert(area.w * area.h <= (menuPanelW + 2) * (menuPanelH + 2));
            uint32_t *row = malloc(w * 4), *part = malloc(area.w * 4);
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < w; x++)
                    row[x] = rand();
                menuDim(row, w);
                for (int x = 0; x < w; x++)
                    assert((row[x] & 255) <= 38 && (row[x] >> 8 & 255) <= 38 && row[x] >> 24 == 255);
                menuBlendRow(copy, &places, w, h, y, 0, w, row);
                if (y < area.y || y >= area.y + area.h)
                    continue;
                // Перерисовка одних пунктов дает тот же кадр, что и полная.
                memcpy(part, row + area.x, area.w * 4);
                menuBlendRow(copy, &panel, w, h, y, area.x, area.w, part);
                menuBlendRow(copy, &panel, w, h, y, 0, w, row);
                if (!round || w == 960)
                    assert(round || !memcmp(part, row + area.x, area.w * 4));
            }
            free(row);
            free(part);
        }
        free(copy);
    }
    free(art);
    puts("menu draw: PASS");
    return 0;
}
