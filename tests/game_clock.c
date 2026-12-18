// Проверка частоты в играх: cc tests/game_clock.c -o build/game_clock && build/game_clock
#include "../plugin/cover/clock.h"
#include <assert.h>
#include <stdio.h>

static int64_t now = 1;
// need: на какой частоте игра выдает полные кадры, limit: больше она не покажет никогда.
static int play(GameClock *c, int need, int limit, int seconds, int *changes) {
    int top = 0;
    for (int i = 0; i < seconds * 2; i++) {
        now += 500000;
        int fps = 600 * gameClockMhz[c->level] / need;
        fps = fps < limit ? fps : limit;
        const int before = c->level;
        // Запас виден, только если игра сама быстрее цели.
        const int speed = 600 * gameClockMhz[c->level] / need;
        const int real = speed < limit ? speed : limit;
        if (fps > c->target)
            fps = c->target;
        gameClockWindow(c, now, fps, real > c->target ? 100 - c->target * 100 / real : 0);
        assert(c->level >= 0 && c->level <= c->top);
        if (changes && before != c->level)
            ++*changes;
        top += c->level == c->top;
    }
    return top;
}

// Игра готовит кадр за cost, вывод ждет нас и, если synced, обновления экрана.
static int shown(int fps, int cost, int synced) {
    GameCap cap = {0, 0};
    const int period = gameCapPeriodUs(fps), screen = 16683;
    int64_t t = 1000;
    int frames = 0;
    while (t < 10000000) {
        t += cost;
        int wanted = synced;
        const int wait = gameCapWait(&cap, t, period, &wanted);
        assert(wait >= 0 && wait <= period);
        if (wait) {
            t += wait + 100; // Задержка всегда чуть длиннее.
            if (wanted)
                t = (t / screen + 1) * screen + 20;
        }
        gameCapShown(&cap, t, period);
        frames++;
    }
    return frames;
}

int main(void) {
    for (int synced = 0; synced < 2; synced++) {
        const int costs[] = {500, 3000, 9000, 14000, 16000};
        for (int i = 0; i < 5; i++) {
            const int half = shown(30, costs[i], synced), full = shown(60, costs[i], synced);
            assert(half >= 295 && half <= 303 && full >= 585 && full <= 605);
        }
        assert(shown(30, 16683, synced) <= 303); // Игра сама идет с экраном, 60 кадров.
        assert(shown(60, 16690, synced) >= 595);
        assert(shown(30, 50000, synced) >= 198); // Медленную игру не тормозим.
    }
    GameBuffer buffer = {0, 0};
    int fresh = 0;
    for (int i = 0; i < 600; i++) // 60 выводов в секунду, каждый кадр дважды.
        fresh += !gameFrameRepeated(&buffer, (char *)1 + i / 2 % 3, 1000 + i * 16683);
    assert(fresh == 300);
    fresh = 0;
    for (int i = 600; i < 1200; i++) // Один буфер на всю игру.
        fresh += !gameFrameRepeated(&buffer, (char *)9, 1000 + i * 16683);
    assert(fresh > 580);
    assert(gameFrameDoubled(1, 16683) && !gameFrameDoubled(1, 50) && !gameFrameDoubled(0, 33367));
    const int top = gameClockLevels - 1;
    GameClock c;
    gameClockInit(&c, 60, top);
    play(&c, 105, 600, 40, 0); // Легкая игра: вниз до предела.
    assert(c.level == 0);
    play(&c, 200, 600, 5, 0); // Нагрузка выросла: сразу вверх.
    assert(c.level >= 1 && c.level <= 2);
    int changes = 0;
    play(&c, 200, 600, 600, &changes);
    assert(c.level == 1 && changes <= 16); // Попытки снизить все реже.
    play(&c, 495, 600, 6, 0); // Нужен разгон.
    assert(c.level == top);
    gameClockInit(&c, 60, top - 1); // Без разгона выше 444 не идем.
    play(&c, 495, 600, 60, 0);
    assert(c.windows[top - 1] > 100 && !c.windows[top]);
    // Игра сама держит 30: разгон не помогает, на нем почти не бываем.
    gameClockInit(&c, 60, top);
    const int high = play(&c, 105, 300, 600, 0);
    assert(high < 40);
    play(&c, 105, 600, 2, 0); // Снова 60.
    assert(c.goal == 600);
    // Цель 30: частота падает, пока хватает на 30.
    gameClockInit(&c, 30, top);
    int enough = 0, weak = 0;
    for (int i = 0; i < 600; i++) { // На 222 было бы 31: впритык, но без просадок.
        play(&c, 430, 600, 1, 0);
        enough += c.level >= 1 && c.level <= 2;
        weak += c.weak != 0;
    }
    assert(enough > 590 && !weak && !c.lows);
    // На 222 было бы 27: пробуем редко, просадки короткие.
    gameClockInit(&c, 30, top);
    play(&c, 490, 600, 1200, 0);
    printf("tight game: %u low windows of 2400\n", c.lows);
    assert(c.windows[2] > 2200 && c.lows <= 36);
    play(&c, 60, 600, 600, 0); // Идет вровень с экраном.
    assert(c.level <= 1);
    play(&c, 60, 2000, 60, 0); // Запас виден целиком: опускаемся до предела.
    assert(c.level == 0);
    // Игра сама держит 29,2 кадра, частота ей не важна: разгон не нужен, ждать нечего.
    // Ожидание вывода при этом похоже на запас, хотя им не является.
    for (int spare = 0; spare <= 12; spare += 4)
    for (int base = 292; base <= 296; base += 4)
    for (int fps = 30; fps <= 60; fps += 30) {
        gameClockInit(&c, fps, top);
        int level = 0, boosted = 0;
        for (int i = 0; i < 1200; i++) {
            now += gameClockWindowUs(fps);
            // На 111 ей уже не хватает. Измерение гуляет на полпроцента.
            gameClockWindow(&c, now, (c.level ? base : 250) + i % 3 - 1, spare);
            level += c.level == 1;
            boosted += c.level == top;
        }
        printf("%d fps x10, spare %d, target %d: 222 MHz %d%%, 500 MHz %d%%\n", base, spare, fps, level / 12, boosted / 12);
        assert(level > 840 && boosted < 60);
    }
    // Темп 29,4 с просадками, которые от частоты не зависят: подгрузка города, взрывы. Разгон не нужен.
    for (int fps = 30; fps <= 60; fps += 30)
        for (int rare = 8; rare <= 24; rare += 8) {
            unsigned seed = 7;
            gameClockInit(&c, fps, top);
            int low = 0, high = 0, left = 0;
            for (int i = 0; i < 3600; i++) {
                now += gameClockWindowUs(fps);
                seed = seed * 1103515245u + 12345u;
                const int dice = (int)(seed >> 16 & 0x7FFF);
                if (!left && dice % rare == 0)
                    left = dice % 4 == 0 ? 2 : 1; // Чаще одно окно, иногда два подряд.
                const int dip = left > 0 && left--;
                const int shown = (c.level ? 294 : 200) + dice % 7 - 3 - (dip ? 20 + dice % 40 : 0);
                gameClockWindow(&c, now, shown, 7);
                low += c.level <= 2;
                high += c.level >= 4;
            }
            printf("dips 1/%d, target %d: up to 333 MHz %d%%, 444 and 500 %d%%\n", rare, fps,
                   low / 36, high / 36);
            assert(low > 2520 && high < 540);
        }
    // Частота помогает, но едва: 28,6 кадра на 333 и 29,4 на 500. Меню открывают каждые 10 секунд.
    for (int menu = 0; menu < 2; menu++) {
        const int speed[gameClockLevels] = {200, 276, 286, 288, 291, 294};
        unsigned seed = 11;
        int low = 0, high = 0;
        gameClockInit(&c, 30, top);
        for (int i = 0; i < 3600; i++) {
            now += gameClockWindowUs(30);
            seed = seed * 1103515245u + 12345u;
            const int dice = (int)(seed >> 16 & 0x7FFF);
            gameClockWindow(&c, now, speed[c.level] + dice % 13 - 6 - (dice % 16 == 0 ? 30 : 0), 7);
            if (menu && i % 10 == 9)
                gameClockPause(&c);
            low += c.level <= 2;
            high += c.level >= 4;
        }
        printf("small gain, menu %d: up to 333 MHz %d%%, 444 and 500 %d%%\n", menu, low / 36, high / 36);
        assert(low > 2880 && high < 360);
    }
    // Не хватает графики: до разгона дело не доходит.
    gameClockInit(&c, 60, top);
    int fine = 0;
    for (int i = 0; i < 1200; i++) {
        now += 500000;
        gameClockWindow(&c, now, c.level >= gameClockGraphics ? 600 : 400, 0);
        fine += c.level == gameClockGraphics;
    }
    assert(fine > 1080);
    // Пауза посреди подъема не оставляет разгон.
    gameClockInit(&c, 60, top);
    play(&c, 900, 600, 1, 0);
    gameClockPause(&c);
    assert(c.level == gameClockStart && c.climbFrom == -1);
    puts("game clock: PASS");
}
