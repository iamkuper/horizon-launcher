// Подбор частоты процессора под число кадров игры. Без системных вызовов: tests/game_clock.c.
// Чем занята игра, снаружи не видно, поэтому частоту пробуем: мало кадров - выше, хватает - ниже.
#ifndef HORIZON_CLOCK_H
#define HORIZON_CLOCK_H
#include <stdint.h>

// Значения настройки лаунчера и метки запуска.
enum { gameClockOff, gameClock60, gameClock30, gameClock500, gameClock444, gameClockModes };

// Графику и шину поднимаем раньше, чем процессор выше 333: игре может не хватать именно их.
enum { gameClockLevels = 6, gameClockStart = 2, gameClockGraphics = 3 };
static const int gameClockMhz[gameClockLevels] = {111, 222, 333, 333, 444, 500};

enum {
    gameClockCalm = 8,           // Столько хороших окон подряд до попытки снизить.
    gameClockAgain = 12,         // Просела снова в этом сроке после возврата: частоты и правда мало.
    gameClockTight = 2,          // С какого раза пробуем снизить без видимого запаса.
    gameClockWatch = 6,          // Столько окон после снижения сравниваем с тем, что было до него.
    gameClockHoldUs = 15000000, gameClockHoldSlowUs = 60000000, gameClockHoldMaxUs = 240000000,
    gameClockClimbMaxUs = 60000000 // Дольше не миримся с недобором: сцена могла стать легче.
};

typedef struct {
    int target, top;             // Кадры в секунду x10 и верхний уровень.
    int level;
    int goal;                    // Сколько игра может: не больше target.
    int weak;                    // Последние пять окон: бит 1 - кадров меньше цели.
    int tight;                   // Сколько раз подряд запас выглядел недостаточным.
    int calm[gameClockCalm];     // Кадры спокойных окон.
    int usual[gameClockLevels];  // Обычные кадры на каждой ступени, 0: неизвестно.
    int sinceReturn;             // Окна с прошлого возврата после ложной тревоги.
    int before, dropLow;         // Обычные кадры до снижения и окна хуже них после него.
    int above;                   // Окон подряд лучше, чем ждали.
    int good, sinceDrop, skip;   // skip: окно сразу после смены частоты не считаем.
    int climbFrom, climbFps;     // Подъем: откуда начали и сколько было кадров. climbFrom -1: нет.
    int64_t goalUntil, climbHold;
    // Итог для журнала: окна на каждом уровне, сколько из них с просадкой, смены уровня.
    uint32_t windows[gameClockLevels], lows, changes;
    int64_t blockedUntil[gameClockLevels], hold[gameClockLevels];
} GameClock;

// При 30 кадрах окно вдвое длиннее: один пропущенный кадр не должен менять частоту.
static inline int gameClockWindowUs(int fps) {
    return fps > 30 ? 500000 : 1000000;
}

static inline void gameClockInit(GameClock *c, int fps, int top) {
    GameClock fresh = {0};
    *c = fresh;
    c->target = c->goal = fps * 10;
    c->top = top;
    c->level = gameClockStart < top ? gameClockStart : top;
    c->climbFrom = -1;
    c->sinceDrop = gameClockWatch;
    c->sinceReturn = gameClockAgain;
}

// Игра прервалась: меню, сон, загрузка без кадров. Окно на границе не считаем, но накопленное
// оставляем: иначе при частых паузах подбор начинался бы заново.
static inline void gameClockPause(GameClock *c) {
    c->skip = 1;
    if (c->climbFrom >= 0)
        c->level = c->climbFrom;
    c->climbFrom = -1;
}

static inline int64_t gameClockLonger(int64_t hold) {
    hold = hold ? hold * 2 : gameClockHoldUs;
    return hold < gameClockHoldMaxUs ? hold : gameClockHoldMaxUs;
}

// Хватит ли запаса на ступень ниже. spare - сколько процентов времени кадр ждал своего срока.
// На нижней ступени та же работа займет больше времени, а двадцатая часть кадра должна остаться.
// limit - сколько процентов кадра игре можно занять на ступени ниже.
static inline int gameClockRoom(const GameClock *c, int spare, int limit) {
    const int now = c->level, next = c->level - 1;
    const int cost = now == gameClockGraphics ? 145 : gameClockMhz[now] * 100 / gameClockMhz[next];
    return (100 - spare) * cost <= limit * 100;
}

// Запас бывает мнимым и недобором: игра может сама держать темп чуть ниже цели. Поэтому при нехватке
// запаса частоту все же пробуем снизить, только позже. Неудачную пробу долго не повторяем.
static inline int gameClockTry(GameClock *c, int spare) {
    if (c->goal >= c->target && !gameClockRoom(c, spare, 95)) {
        // При 60 кадрах игра обычно идет вровень с экраном и запаса не показывает вовсе.
        const int blind = c->target > 300 && spare < 5;
        if (!blind && (!gameClockRoom(c, spare, 150) || ++c->tight < gameClockTight))
            return 0;
    }
    c->tight = 0;
    return 1;
}

// Среднее по порядку значение: редкие просадки его не сдвигают.
static inline int gameClockUsual(const int *fps) {
    for (int i = 0; i < gameClockCalm; i++) {
        int below = 0, same = 0;
        for (int j = 0; j < gameClockCalm; j++) {
            below += fps[j] < fps[i];
            same += fps[j] == fps[i];
        }
        if (below <= gameClockCalm / 2 && below + same > gameClockCalm / 2)
            return fps[i];
    }
    return fps[0];
}

// Окно измерения закончилось. fps - кадры в секунду x10.
static inline void gameClockDecide(GameClock *c, int64_t now, int fps, int spare) {
    if (c->skip) {
        c->skip = 0;
        return;
    }
    // Игра показала больше, чем от нее ждали, или пора проверить снова.
    // Одно удачное окно ни о чем не говорит.
    const int above = fps * 10 > c->goal * 11 || fps * 100 >= c->target * 99;
    c->above = above ? c->above + 1 : 0;
    const int better = c->above >= 3;
    // Сразу после снижения срок не проверяем: старый недобор приняли бы за вину новой ступени.
    if (c->goal < c->target && (better || (now >= c->goalUntil && c->sinceDrop >= gameClockWatch))) {
        if (better)
            c->climbHold = 0;
        c->goal = c->target;
        c->good = 0;
    }
    // Короткие просадки бывают на любой частоте: игра подгружает данные. Поэтому смотрим на большинство
    // окон, кроме провала, при котором игра явно не тянет.
    // Недобор в пару кадров разгона не стоит: он дает доли кадра, а батарею тратит заметно.
    const int weak = fps * 100 < c->goal * 93;
    c->weak = (c->weak << 1 | weak) & 31;
    int count = 0;
    for (int i = 0; i < 5; i++)
        count += c->weak >> i & 1;
    // Во время подъема хватает одного окна: выше смотрим, стало ли лучше.
    const int low = fps * 100 < c->goal * 75 || (weak && (c->climbFrom >= 0 || count >= 3));
    if (c->sinceDrop < gameClockWatch) {
        c->sinceDrop++;
        c->dropLow += fps * 100 < c->before * 97;
        if (c->dropLow >= 4 || (c->dropLow == 3 && c->sinceDrop == 3) || fps * 100 < c->before * 75) {
            c->good = c->weak = 0;
            // Уровень только что понизили: возвращаемся и долго его не пробуем.
            // Без видимого запаса при 30 кадрах проба заметна глазу, повторяем ее редко.
            c->hold[c->level] = gameClockLonger(c->hold[c->level]);
            if (c->target <= 300 && c->hold[c->level] < gameClockHoldSlowUs)
                c->hold[c->level] = gameClockHoldSlowUs;
            c->blockedUntil[c->level] = now + c->hold[c->level];
            c->sinceDrop = gameClockWatch;
            c->level++;
            c->skip = 1;
            return;
        }
        // Ступень подошла, прежние неудачи забываем.
        if (c->sinceDrop == gameClockWatch)
            c->hold[c->level] = 0;
    }
    if (c->climbFrom < 0 && c->sinceReturn < gameClockAgain)
        c->sinceReturn++;
    if (low) {
        c->good = c->weak = 0;
        if (c->climbFrom < 0) {
            c->climbFrom = c->level;
            c->climbFps = fps;
        }
        // Не хватает пары процентов, и ступень ничего не дала: темп держит сама игра.
        const int own = c->level > c->climbFrom && c->climbFps * 100 >= c->target * 95 &&
                        fps * 1000 < c->climbFps * 1015;
        if (c->level < c->top && !own) {
            // Кадров намного меньше: поднимаемся через ступень.
            c->level += fps * 100 < c->goal * 75 && c->level + 1 < c->top ? 2 : 1;
            c->skip = 1;
            return;
        }
        // Выше некуда. Если прибавки нет, игру держит не процессор: незачем греть приставку.
        if (fps * 100 < c->climbFps * 103) {
            c->level = c->climbFrom;
            fps = fps < c->climbFps ? fps : c->climbFps;
        }
        c->skip = 1;
        c->climbFrom = -1;
        c->climbHold = gameClockLonger(c->climbHold);
        c->goal = fps < c->target ? fps : c->target;
        // До цели не хватает пары процентов: так игра держит свой темп, проверяем редко.
        if (c->goal * 100 >= c->target * 95)
            c->climbHold = gameClockHoldMaxUs;
        else if (c->climbHold > gameClockClimbMaxUs)
            c->climbHold = gameClockClimbMaxUs;
        c->goalUntil = now + c->climbHold;
        return;
    }
    // Кадры вернулись к обычным для прежней ступени: просадка прошла сама, частота ни при чем.
    if (c->climbFrom >= 0 && c->level > c->climbFrom && c->sinceReturn >= gameClockAgain &&
        fps * 100 < c->usual[c->climbFrom] * 103) {
        c->level = c->climbFrom;
        c->climbFrom = -1;
        c->sinceReturn = 0;
        c->good = c->weak = 0;
        c->skip = 1;
        return;
    }
    // Подъем помог: ниже кадров не хватало, сразу обратно не идем.
    if (c->climbFrom >= 0 && c->level > 0)
        c->blockedUntil[c->level - 1] = now + gameClockHoldUs;
    c->climbFrom = -1;
    c->calm[c->good] = fps;
    if (++c->good < gameClockCalm)
        return;
    c->good = 0;
    c->usual[c->level] = gameClockUsual(c->calm);
    if (c->level > 0 && now >= c->blockedUntil[c->level - 1] && gameClockTry(c, spare)) {
        c->level--;
        c->before = c->usual[c->level + 1];
        c->sinceDrop = c->dropLow = 0;
        c->skip = 1;
    }
}

static inline void gameClockWindow(GameClock *c, int64_t now, int fps, int spare) {
    const int before = c->level;
    c->windows[before]++;
    c->lows += fps * 100 < c->target * 95;
    gameClockDecide(c, now, fps, spare);
    c->changes += before != c->level;
}

// Некоторые игры показывают один и тот же кадр дважды. Повтор - тот же буфер, что и в прошлый раз.
// Если буфер не меняется дольше gameRepeatUs, он у игры один, и новым считаем каждый вывод.
enum { gameRepeatUs = 250000 };
typedef struct {
    const void *base;
    int64_t since;
} GameBuffer;

static inline int gameFrameRepeated(GameBuffer *b, const void *base, int64_t now) {
    if (base != b->base || now < b->since) {
        b->base = base;
        b->since = now;
        return 0;
    }
    return now - b->since < gameRepeatUs;
}

// Между показами одного кадра игра ждала обновления экрана: значит, кадр занял не меньше двух
// обновлений, и быстрее 30 она не идет. Два вывода подряд без ожидания так не считаем.
static inline int gameFrameDoubled(int repeated, int64_t sinceFresh) {
    return repeated && sinceFresh >= 8000;
}

// Закрепление кадров: через сколько микросекунд можно выводить кадр. Без счетчика экрана, только по
// времени. Немного раньше срока, остаток добирает ожидание обновления экрана.
enum { gameCapEarlyUs = 4000, gameCapNearUs = 1500 };
typedef struct {
    int64_t last, due; // Прошлый кадр и срок следующего.
} GameCap;

static inline int gameCapPeriodUs(int fps) {
    return fps > 30 ? 16683 : 33367;
}

// Сколько ждать, 0: кадр не раньше срока. screen: есть ли ожидание обновления экрана, на выходе -
// нужно ли оно после паузы. Если до срока чуть-чуть, оно пропустило бы целое обновление.
static inline int gameCapWait(const GameCap *cap, int64_t now, int period, int *screen) {
    const int64_t due = *screen ? cap->last + period : cap->due, left = due - now;
    if (!cap->last || now < cap->last || left <= 0 || left > period) {
        *screen = 0;
        return 0;
    }
    if (!*screen || left <= gameCapNearUs) {
        *screen = 0;
        return (int)left;
    }
    return left > gameCapEarlyUs ? (int)left - gameCapEarlyUs : 1;
}

static inline void gameCapShown(GameCap *cap, int64_t now, int period) {
    cap->last = now;
    // Без ожидания экрана ошибка задержки не должна копиться.
    cap->due = now - cap->due < period ? cap->due + period : now + period;
    if (cap->due <= now || cap->due > now + period)
        cap->due = now + period;
}
#endif
