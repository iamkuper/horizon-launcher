// Проверка частоты в играх: cc tests/game_clock.c -o build/game_clock && build/game_clock
#include "../plugin/cover/clock.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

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
    // Игра показывает каждый кадр дважды и ждет экран после каждого показа: own - обновлений на кадр.
    // Быструю закрепляем на цели, а ту, что сама идет в 30 с просадками, не трогаем совсем.
    for (int own = 1; own <= 2; own++)
        for (int fps = 30; fps <= 60; fps += 30) {
            const int period = gameCapPeriodUs(fps), vsync = 16683;
            GameCap cap = {0, 0};
            GamePace pace = {0, 0, 0};
            int64_t t = 1000, from = 0;
            int frames = 0, held = 0;
            for (int i = 0; i < 1200; i++) {
                if (i == 100) // Начало пропускаем: средний темп еще не известен.
                    from = t, frames = held = 0;
                int screen = 1;
                const int64_t at = t;
                if (gamePaceFast(&pace, t, period)) {
                    const int wait = gameCapWait(&cap, t, period, &screen);
                    if (wait) {
                        t += wait + 50;
                        if (screen)
                            t = (t / vsync + 1) * vsync + 20;
                        held++;
                    }
                    pace.held = (int)(t - at);
                }
                gameCapShown(&cap, t, period);
                frames++;
                t = (t / vsync + own + (own == 2 && i % 9 == 0)) * vsync + 30; // Иногда кадр опаздывает.
            }
            const int shown = (int)((int64_t)frames * 10000000 / (t - from));
            printf("own pace %d, target %d: %d fps x10, held %d\n", 60 / own, fps, shown, held);
            assert(own == 1 ? shown >= fps * 10 - 12 && shown <= fps * 10 + 12 : !held);
        }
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
                high += c.level >= 3;
            }
            printf("dips 1/%d, target %d: up to 333 MHz %d%%, 444 and 500 %d%%\n", rare, fps,
                   low / 36, high / 36);
            assert(low > 2520 && high < 540);
        }
    // Частота помогает, но едва: 28,6 кадра на 333 и 29,4 на 500. Меню открывают каждые 10 секунд.
    for (int menu = 0; menu < 2; menu++) {
        const int speed[gameClockLevels] = {200, 276, 286, 291, 294};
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
            high += c.level >= 3;
        }
        printf("small gain, menu %d: up to 333 MHz %d%%, 444 and 500 %d%%\n", menu, low / 36, high / 36);
        assert(low > 2880 && high < 360);
    }
    // Модели игр с известной нагрузкой: тысячи процентов x МГц на кадр, графика и просадки.
    // best - чего игра достигает на самых высоких частотах.
    static const struct {
        const char *name;
        int work, graphics;  // Процессор: нагрузка x МГц при 30 кадрах. Графика: кадры x10 без подъема.
        int dips, spin;      // Просадки из-за карты памяти; пустое ожидание занимает ядро.
        int cpuMin, cpuMax;  // В каких пределах должна быть средняя частота.
        int gpuMin, gpuMax;  // Сколько процентов времени графика поднята.
    } games[] = {
        {"light", 9000, 900, 0, 0, 111, 180, 0, 2},
        {"medium", 25000, 900, 0, 0, 222, 345, 0, 4},
        {"CPU bound", 46000, 900, 0, 0, 440, 500, 0, 12},
        {"GPU bound", 16000, 250, 0, 0, 180, 270, 85, 100},
        {"both", 42000, 250, 0, 0, 400, 500, 85, 100},
        {"card reads", 20000, 900, 1, 0, 180, 340, 0, 12},
        {"idle loop", 20000, 900, 1, 1, 111, 400, 0, 25},
    };
    for (unsigned g = 0; g < sizeof games / sizeof *games; g++) {
        unsigned seed = 5;
        int64_t mhz = 0, frames = 0, best = 0;
        int gpu = 0, left = 0;
        gameClockInit(&c, 30, top);
        for (int i = 0; i < 3600; i++) {
            now += gameClockWindowUs(30);
            seed = seed * 1103515245u + 12345u;
            const int dice = (int)(seed >> 16 & 0x7FFF), f = gameClockMhz[c.level];
            if (games[g].dips && !left && dice % 30 == 0)
                left = 4 + dice / 30 % 10;
            const int dip = left > 0 && left--, card = dip ? 215 + dice % 50 : 300;
            int fps = 300 * f * 100 / games[g].work, limit = 300 * 50000 / games[g].work;
            const int shade = games[g].graphics * (c.gpu ? 145 : 100) / 100;
            const int full = games[g].graphics * 145 / 100;
            fps = fps < shade ? fps : shade;
            const int raw = fps;
            fps = fps < card ? fps : card;
            limit = limit < full ? limit : full;
            limit = limit < card ? limit : card;
            c.peak = games[g].work * fps / 300 / f;
            c.busy = games[g].spin ? 120 : c.peak + 12;
            c.peak = games[g].spin ? 100 : c.peak;
            mhz += f;
            gpu += c.gpu;
            frames += fps;
            best += limit;
            gameClockWindow(&c, now, fps + dice % 7 - 3, raw > 300 ? 100 - 30000 / raw : 0);
            assert(c.level >= 0 && c.level <= c.top);
        }
        printf("%-10s %3d MHz, graphics up %2d%%, %d%% of possible frames, %u changes\n", games[g].name,
               (int)(mhz / 3600), gpu / 36, (int)(frames * 100 / best), c.changes);
        assert(frames * 100 >= best * 97);
        assert(mhz / 3600 >= games[g].cpuMin && mhz / 3600 <= games[g].cpuMax);
        assert(gpu / 36 >= games[g].gpuMin && gpu / 36 <= games[g].gpuMax);
    }
    // Тяжелая игра, которую держит карта памяти: 23-29 кадров от места к месту, частота ни при чем.
    // Работа процессора та же на любой частоте. Выше 333 МГц делать нечего.
    for (unsigned city = 1; city <= 12; city++) {
        unsigned seed = city * 977;
        int high = 0, place = 280, until = 0;
        int64_t mhz = 0;
        gameClockInit(&c, 30, top);
        for (int i = 0; i < 3600; i++) {
            now += gameClockWindowUs(30);
            seed = seed * 1103515245u + 12345u;
            const int dice = (int)(seed >> 16 & 0x7FFF), f = gameClockMhz[c.level];
            if (i >= until) {
                place = 225 + dice % 70;
                until = i + 8 + dice / 70 % 40;
            }
            const int fps = (c.level < 2 ? place * 7 / 10 : place) + dice % 21 - 10;
            const int work = 44000 + (fps - 230) * 160;
            c.busy = work / f + dice % 9 - 4;
            c.busy = c.busy > 290 ? 290 : c.busy;
            c.peak = c.busy * (42 + dice % 20) / 100;
            c.peak = c.peak > 100 ? 100 : c.peak;
            gameClockWindow(&c, now, fps > 300 ? 300 : fps, 0);
            high += c.level > 2;
            mhz += gameClockMhz[c.level];
        }
        printf("city %2u: %d MHz, above 333 %d%%\n", city, (int)(mhz / 3600), high / 36);
        assert(high / 36 <= 10);
    }
    // Гонка раскладывает работу на все три ядра: в тяжелых местах сумма около 180%, но ни одно
    // ядро не занято больше 87%. Частота ей помогает, и ее надо поднимать.
    for (unsigned race = 1; race <= 6; race++) {
        unsigned seed = race * 977;
        int need = 85000, until = 0;
        int64_t mhz = 0, frames = 0, best = 0;
        gameClockInit(&c, 30, top);
        for (int i = 0; i < 3600; i++) {
            now += gameClockWindowUs(30);
            seed = seed * 1103515245u + 12345u;
            const int dice = (int)(seed >> 16 & 0x7FFF), f = gameClockMhz[c.level];
            if (i >= until) {
                need = 70000 + dice % 25000;
                until = i + 8 + dice / 70 % 40;
            }
            int fps = 300 * 180 * f / need, most = 300 * 180 * 500 / need;
            fps = (fps < 300 ? fps : 300) + dice % 13 - 6;
            c.busy = need / 300 * fps / f + dice % 15 - 7;
            c.peak = c.busy * (38 + dice % 8) / 100;
            gameClockWindow(&c, now, fps, 0);
            mhz += f;
            frames += fps;
            best += most < 300 ? most : 300;
        }
        printf("race %u: %d MHz, %d%% of possible frames\n", race, (int)(mhz / 3600), (int)(frames * 100 / best));
        assert(frames * 100 >= best * 93);
    }
    // Легкая игра 40 минут: 222 хватает, 111 нет. Просадка от пробы не больше одной за всю игру.
    // spin: одно ядро занято пустым ожиданием, заранее не рассчитать. Потом работы вдвое меньше.
    for (int spin = 0; spin < 2; spin++) {
        gameClockInit(&c, 30, top);
        int freezes = 0, deep = 0;
        for (int i = 0; i < 3600; i++) {
            now += gameClockWindowUs(30);
            const int light = i >= 2400, f = gameClockMhz[c.level], need = light ? 90 : 170;
            const int work = light ? 15000 : 33300, wobble = i * 7 % 11 - 5;
            c.peak = spin ? 100 : work / f / 3 + 5;
            c.busy = (spin ? 130 : work / f) + wobble;
            freezes += f < need;
            deep += light && !c.level;
            gameClockWindow(&c, now, f < need ? 300 * f / need : 300, 49);
        }
        printf("floor, spin %d: %d slow windows, then 111 MHz %d%%\n", spin, freezes, deep / 12);
        assert(freezes <= (spin ? 14 : 0) && (spin || deep > 1080));
    }
    // Случайные игры с резкими скачками: ступень не выходит за таблицу.
    for (int round = 0; round < 2000; round++) {
        srand(round);
        const int fps = round % 2 ? 60 : 30, known = round % 4 > 1;
        int base = 100 + rand() % 500;
        gameClockInit(&c, fps, top - (round % 3 == 0));
        for (int i = 0; i < 2000; i++) {
            now += gameClockWindowUs(fps);
            if (rand() % 40 == 0)
                base = 50 + rand() % 560;
            int shown = base + rand() % 41 - 20;
            if (rand() % 12 == 0)
                shown = shown * (30 + rand() % 70) / 100;
            c.peak = known ? rand() % 101 : -1;
            c.busy = known ? c.peak + rand() % 200 : -1;
            gameClockWindow(&c, now, shown < fps * 10 ? shown : fps * 10, rand() % 30);
            if (rand() % 100 == 0)
                gameClockPause(&c);
            assert(c.level >= 0 && c.level <= c.top && (c.gpu == 0 || c.gpu == 1));
        }
    }
    // Не хватает графики, нагрузка неизвестна: до разгона дело не доходит.
    gameClockInit(&c, 60, top);
    int fine = 0;
    for (int i = 0; i < 1200; i++) {
        now += 500000;
        gameClockWindow(&c, now, c.gpu && c.level ? 600 : 400, 0);
        fine += c.gpu && c.level < 3;
    }
    assert(fine > 1080);
    // Пауза посреди подъема не оставляет разгон.
    gameClockInit(&c, 60, top);
    play(&c, 900, 600, 1, 0);
    gameClockPause(&c);
    assert(c.level == gameClockStart && !c.climbing && !c.gpu);
    puts("game clock: PASS");
}
