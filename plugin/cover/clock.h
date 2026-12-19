// Подбор частот под число кадров игры. Без системных вызовов: tests/game_clock.c.
// Процессор и графика - две отдельные ручки. Нагрузка ядер подсказывает, за какую браться:
// ядро занято целиком - не хватает процессора, ядра свободны - игра ждет графику или карту памяти.
// Помогло ли, всегда решает число кадров. Без данных о нагрузке работает то же самое, только пробами.
#ifndef HORIZON_CLOCK_H
#define HORIZON_CLOCK_H
#include <stdint.h>

// Значения настройки лаунчера и метки запуска.
enum { gameClockOff, gameClock60, gameClock30, gameClock500, gameClock444, gameClockModes };

enum { gameClockLevels = 5, gameClockStart = 2 };
static const int gameClockMhz[gameClockLevels] = {111, 222, 333, 444, 500};

enum { gameAxisCpu, gameAxisGpu, gameAxes };
enum {
    gameClockCalm = 8,           // Столько хороших окон подряд до попытки снизить.
    gameClockAgain = 12,         // Просела снова в этом сроке после возврата: частоты и правда мало.
    gameClockTight = 2,          // С какого раза пробуем снизить без видимого запаса.
    gameClockWatch = 6,          // Столько окон после снижения сравниваем с тем, что было до него.
    gameClockFree = 95,          // Сумма по трем ядрам игр, %. Упертый поток один дал бы 100.
    gameClockWide = 155,         // Игра нагружает все три ядра сразу: ни одно может не дойти до предела.
    gameClockSure = 85,          // До такой суммы снижаем процессор без пробы.
    gameClockSpin = 90,          // Ядро занято и на подходящей частоте: похоже на пустое ожидание.
    gameClockHot = 95,           // Одно ядро занято настолько: процессор под подозрением первым.
    gameGraphicsCost = 145,      // Во сколько раз дольше кадр без поднятой графики, %.
    gameClockHoldUs = 15000000, gameClockHoldSlowUs = 60000000, gameClockHoldMaxUs = 240000000,
    gameClockFloorUs = 1200000000, // Столько помним нижнюю границу: просадка могла совпасть случайно.
    gameClockFull = 270,         // Больше трех ядер не дадут: такую ступень и не пробуем.
    gameClockUselessMaxUs = 120000000, // Помочь может уже в следующей сцене.
    gameClockClimbMaxUs = 60000000 // Дольше не миримся с недобором: сцена могла стать легче.
};

typedef struct {
    int target, top;             // Кадры в секунду x10 и верхняя ступень процессора.
    int level, gpu;              // Ступень процессора и поднята ли графика с шиной.
    int busy, peak;              // Три ядра игр: сумма и самое занятое, %. Задают до окна, -1: неизвестно.
    int goal;                    // Сколько игра может: не больше target.
    int weak;                    // Последние пять окон: бит 1 - кадров меньше цели.
    int skip;                    // Окно сразу после смены частоты не считаем.
    int above;                   // Окон подряд лучше, чем ждали.
    int good, calm[gameClockCalm]; // Спокойные окна и кадры в них.
    int calmWork, calmPeak;      // Работа и самое занятое ядро в сумме за эти окна, -1: неизвестны.
    int work, steadyPeak;        // То же, среднее за последние восемь спокойных окон.
    // Нижняя граница: при такой работе этой ступени не хватило. Снова пробуем, когда ее станет меньше.
    int floorWork[gameClockLevels], floorNext; // floorNext: ступень, работу для которой еще измеряем.
    int64_t floorUntil[gameClockLevels];
    int usual[2][gameClockLevels]; // Обычные кадры при каждом сочетании частот, 0: неизвестно.
    int sinceReturn;             // Окна с прошлого возврата после ложной тревоги.
    int tight[gameAxes];         // Сколько раз подряд запас выглядел недостаточным.
    // Снижение: какую ручку, с какой ступени, кадры до него и окна хуже них после.
    int dropAxis, dropFrom, before, dropLow, sinceDrop;
    // Подъем: откуда начали, что пробуем сейчас (-1: еще ничего) и с чего начинали эту пробу.
    int climbing, fromLevel, fromGpu, fromFps, axis, tried, axisLevel, axisFps;
    int pending;                 // Процессор поднят без явной пользы: ждем, что покажет графика вместе с ним.
    int64_t goalUntil, climbHold;
    int64_t uselessUntil[gameAxes], uselessHold[gameAxes]; // Подъем недавно не помог.
    int uselessWork;             // При какой работе процессора (нагрузка x МГц) он не помог.
    int64_t blockedUntil[gameClockLevels], hold[gameClockLevels]; // Неудачные снижения.
    int64_t gpuBlockedUntil, gpuHold;
    // Итог для журнала.
    uint32_t windows[gameClockLevels], gpuWindows, lows, changes, useless[gameAxes];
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
    c->busy = c->peak = c->work = c->steadyPeak = c->floorNext = -1;
    c->sinceDrop = gameClockWatch;
    c->sinceReturn = gameClockAgain;
}

// Игра прервалась: меню, сон, загрузка без кадров. Окно на границе не считаем, но накопленное
// оставляем: иначе при частых паузах подбор начинался бы заново.
static inline void gameClockPause(GameClock *c) {
    c->skip = 1;
    if (c->climbing) {
        c->level = c->fromLevel;
        c->gpu = c->fromGpu;
        c->climbing = 0;
    }
}

static inline int64_t gameClockLonger(int64_t hold, int64_t least, int64_t most) {
    hold = hold ? hold * 2 : least;
    return hold < least ? least : hold < most ? hold : most;
}

// Ни один поток игры не занимает ядро целиком: процессор ее не держит. Ниже 333 МГц смотрим на
// сумму: поток может переходить с ядра на ядро. Выше нужен явный признак:
// одно ядро занято целиком или хорошо загружены все три. Иначе разгон впустую.
static inline int gameClockIdle(const GameClock *c) {
    return c->busy >= 0 &&
           (c->busy < gameClockFree || (c->level >= gameClockStart && c->peak < gameClockHot && c->busy < gameClockWide));
}

// Работа, которую игра просит у процессора. От частоты почти не зависит.
static inline int gameClockWork(const GameClock *c) {
    return c->busy * gameClockMhz[c->level];
}

// Только ниже 333 МГц: там проба видна глазу, а предел процессора настоящий. Выше кадры чаще меняет
// сама сцена, и запомненная граница вела бы частоту только вверх.
static inline void gameClockFloor(GameClock *c, int level, int64_t now) {
    if (level >= gameClockStart)
        return;
    c->floorWork[level] = c->work;
    c->floorUntil[level] = now + gameClockFloorUs;
}

// Этой ступени не хватит: уже не хватало при почти такой же работе или она не по силам трем ядрам.
// Ядро, занятое целиком, может быть и пустым ожиданием, тогда расчету не верим.
static inline int gameClockBelow(const GameClock *c, int level, int64_t now) {
    if (c->work < 0 || c->steadyPeak >= gameClockSpin)
        return 0;
    return (now < c->floorUntil[level] && c->work / 4 >= c->floorWork[level] / 5) ||
           c->work > gameClockFull * gameClockMhz[level];
}

// Сразу на сколько ступеней вниз можно уйти по расчету. Возвращает ступень, текущую - если никак.
static inline int gameClockLowest(const GameClock *c, int64_t now) {
    int level = c->level;
    while (c->work >= 0 && level > 0 && now >= c->blockedUntil[level - 1] &&
           !gameClockBelow(c, level - 1, now) && c->work < gameClockSure * gameClockMhz[level - 1])
        level--;
    return level;
}

// Пробовать ли снизить ручку, когда расчет не помог. spare - сколько процентов времени кадр ждал
// своего срока, cost - во сколько раз дольше станет кадр. Запас бывает мнимым и недобором: игра может
// сама держать темп чуть ниже цели. Поэтому при нехватке запаса пробуем, только позже.
static inline int gameClockTry(GameClock *c, int axis, int cost, int spare) {
    const int used = (100 - spare) * cost;
    if (c->goal >= c->target && used > 95 * 100) {
        // При 60 кадрах игра обычно идет вровень с экраном и запаса не показывает вовсе.
        const int blind = c->target > 300 && spare < 5;
        if (!blind && (used > 150 * 100 || ++c->tight[axis] < gameClockTight))
            return 0;
    }
    c->tight[axis] = 0;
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

static inline void gameClockUseless(GameClock *c, int axis, int64_t now) {
    c->uselessHold[axis] =
        gameClockLonger(c->uselessHold[axis], gameClockHoldSlowUs, gameClockUselessMaxUs);
    c->uselessUntil[axis] = now + c->uselessHold[axis];
    c->useless[axis]++;
}

// Стоит ли поднимать ручку в этой просадке.
static inline int gameClockWorth(const GameClock *c, int axis, int64_t now) {
    if (c->tried >> axis & 1)
        return 0;
    if (axis == gameAxisGpu)
        return !c->gpu && now >= c->uselessUntil[axis];
    if (c->level >= c->top || gameClockIdle(c))
        return 0;
    // Работы стало заметно больше: прежний вывод уже не годится.
    return now >= c->uselessUntil[axis] ||
           (c->busy >= 0 && c->uselessWork > 0 && gameClockWork(c) / 5 > c->uselessWork / 4);
}

// Кадров мало. Поднимаем одну ручку, смотрим на кадры, оставляем или возвращаем, потом другую.
static inline void gameClockClimb(GameClock *c, int64_t now, int fps) {
    const int far = fps * 100 < c->goal * 75;
    int own = 0;
    c->good = c->weak = 0;
    c->skip = 1;
    if (!c->climbing) {
        c->climbing = 1;
        c->fromLevel = c->level;
        c->fromGpu = c->gpu;
        c->fromFps = c->axisFps = fps;
        c->axis = -1;
        c->tried = c->pending = 0;
    } else if (c->axis == gameAxisGpu) {
        c->tried |= 1 << gameAxisGpu;
        if (fps * 100 < c->axisFps * 103) {
            c->gpu = 0;
            gameClockUseless(c, gameAxisGpu, now);
            if (c->pending) {
                c->level = c->fromLevel;
                gameClockUseless(c, gameAxisCpu, now);
            }
            fps = fps < c->axisFps ? fps : c->axisFps;
        }
        c->pending = 0;
        c->axisFps = fps;
    } else if (c->axis == gameAxisCpu) {
        // Не хватает пары процентов, и ступень ничего не дала: темп держит сама игра.
        own = c->fromFps * 100 >= c->target * 95 && fps * 1000 < c->fromFps * 1015;
        const int idle = gameClockIdle(c);
        if (c->level < c->top && !idle && !own) {
            c->level += far && c->level + 1 < c->top ? 2 : 1;
            return;
        }
        c->tried |= 1 << gameAxisCpu;
        // Если ядра при этом свободны, разницу до десятой части дает сама сцена.
        if (fps * 100 < c->axisFps * (idle ? 110 : 103)) {
            c->uselessWork = c->busy >= 0 ? gameClockWork(c) : 0;
            // Процессор освободился, а кадров все еще мало: может не хватать и графики.
            c->pending = idle && !own && c->axisLevel == c->fromLevel &&
                         gameClockWorth(c, gameAxisGpu, now);
            if (!c->pending) {
                c->level = c->axisLevel;
                gameClockUseless(c, gameAxisCpu, now);
                fps = fps < c->axisFps ? fps : c->axisFps;
            }
        }
        c->axisFps = fps;
    }
    const int cpu = !own && gameClockWorth(c, gameAxisCpu, now);
    const int gpu = !own && gameClockWorth(c, gameAxisGpu, now);
    if (cpu || gpu) {
        // Процессор первым, если занят целиком. Когда не ясно, выше 333 сначала пробуем графику.
        const int first = c->peak >= gameClockHot || c->level < gameClockStart;
        c->axis = cpu && (first || !gpu) ? gameAxisCpu : gameAxisGpu;
        c->axisLevel = c->level;
        if (c->axis == gameAxisGpu)
            c->gpu = 1;
        else
            c->level += far && c->level + 1 < c->top ? 2 : 1;
        return;
    }
    // Больше пробовать нечего: миримся с тем, что есть. Незачем греть приставку.
    c->climbing = 0;
    c->climbHold = gameClockLonger(c->climbHold, gameClockHoldUs, gameClockClimbMaxUs);
    c->goal = fps < c->target ? fps : c->target;
    // До цели не хватает пары процентов: так игра держит свой темп, проверяем редко.
    if (c->goal * 100 >= c->target * 95)
        c->climbHold = gameClockHoldMaxUs;
    c->goalUntil = now + c->climbHold;
}

// Снижение не подошло: возвращаем ручку и долго ее не трогаем.
static inline void gameClockUndo(GameClock *c, int64_t now) {
    // Без видимого запаса при 30 кадрах проба заметна глазу, повторяем ее редко.
    const int64_t least = c->target <= 300 ? gameClockHoldSlowUs : gameClockHoldUs;
    if (c->dropAxis == gameAxisGpu) {
        c->gpuHold = gameClockLonger(c->gpuHold, least, gameClockFloorUs);
        c->gpuBlockedUntil = now + c->gpuHold;
        c->gpu = 1;
    } else {
        // Работа измерена до снижения, на ступени, где ее хватало. При пустом ожидании она ничего
        // не значит, и такую пробу просто долго не повторяем.
        const int spin = c->work > 0 && c->steadyPeak >= gameClockSpin;
        if (c->work > 0 && !spin)
            gameClockFloor(c, c->level, now);
        c->hold[c->level] = gameClockLonger(c->hold[c->level], least,
                                            spin ? gameClockFloorUs : gameClockHoldMaxUs);
        c->blockedUntil[c->level] = now + c->hold[c->level];
        c->level = c->dropFrom;
    }
    c->good = c->weak = 0;
    c->sinceDrop = gameClockWatch;
    c->skip = 1;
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
    const int low = fps * 100 < c->goal * 75 || (weak && (c->climbing || count >= 3));
    if (c->sinceDrop < gameClockWatch) {
        c->sinceDrop++;
        c->dropLow += fps * 100 < c->before * 97;
        if (low || c->dropLow >= 4 || (c->dropLow == 3 && c->sinceDrop == 3) ||
            fps * 100 < c->before * 75) {
            // Просадка совпала со снижением случайно: процессор и на новой ступени свободен.
            if (c->dropAxis != gameAxisCpu || !gameClockIdle(c)) {
                gameClockUndo(c, now);
                return;
            }
            c->sinceDrop = gameClockWatch;
        } else if (c->sinceDrop == gameClockWatch) {
            // Снижение подошло, прежние неудачи забываем.
            if (c->dropAxis == gameAxisGpu)
                c->gpuHold = 0;
            else
                c->hold[c->level] = 0;
        }
    }
    if (!c->climbing && c->sinceReturn < gameClockAgain)
        c->sinceReturn++;
    if (low) {
        gameClockClimb(c, now, fps);
        return;
    }
    if (c->climbing) {
        c->climbing = 0;
        // Кадры вернулись к обычным для прежних частот: просадка прошла сама.
        if (c->sinceReturn >= gameClockAgain &&
            fps * 100 < c->usual[c->fromGpu][c->fromLevel] * 103) {
            c->level = c->fromLevel;
            c->gpu = c->fromGpu;
            c->sinceReturn = 0;
            c->good = c->weak = 0;
            c->skip = 1;
            return;
        }
        // Подъем помог: сразу обратно не идем.
        if (c->level > c->fromLevel) {
            c->uselessUntil[gameAxisCpu] = c->uselessHold[gameAxisCpu] = 0;
            c->blockedUntil[c->level - 1] = now + gameClockHoldUs;
            c->floorNext = c->fromLevel;
        }
        if (c->gpu > c->fromGpu) {
            c->uselessUntil[gameAxisGpu] = c->uselessHold[gameAxisGpu] = 0;
            c->gpuBlockedUntil = now + gameClockHoldUs;
        }
    }
    if (!c->good)
        c->calmWork = c->calmPeak = 0;
    c->calmWork = c->busy < 0 || c->calmWork < 0 ? -1 : c->calmWork + gameClockWork(c);
    c->calmPeak += c->peak;
    c->calm[c->good] = fps;
    if (++c->good < gameClockCalm)
        return;
    c->good = 0;
    c->work = c->calmWork < 0 ? -1 : c->calmWork / gameClockCalm;
    c->steadyPeak = c->calmPeak / gameClockCalm;
    if (c->floorNext >= 0 && c->floorNext < c->level && c->work > 0 &&
        c->steadyPeak < gameClockSpin)
        gameClockFloor(c, c->floorNext, now);
    c->floorNext = -1;
    c->usual[c->gpu][c->level] = gameClockUsual(c->calm);
    // Снижаем одну ручку за раз: сначала процессор по расчету, потом графику, потом процессор пробой.
    const int sure = gameClockLowest(c, now);
    int axis = -1, next = c->level;
    if (sure < c->level) {
        axis = gameAxisCpu;
        next = sure;
    } else if (c->gpu && now >= c->gpuBlockedUntil &&
               gameClockTry(c, gameAxisGpu, gameGraphicsCost, spare)) {
        axis = gameAxisGpu;
    } else if (c->level > 0 && now >= c->blockedUntil[c->level - 1] &&
               !gameClockBelow(c, c->level - 1, now) &&
               gameClockTry(c, gameAxisCpu,
                            gameClockMhz[c->level] * 100 / gameClockMhz[c->level - 1], spare)) {
        axis = gameAxisCpu;
        next = c->level - 1;
    }
    if (axis < 0)
        return;
    c->before = c->usual[c->gpu][c->level];
    c->dropAxis = axis;
    c->dropFrom = c->level;
    c->level = next;
    if (axis == gameAxisGpu)
        c->gpu = 0;
    c->sinceDrop = c->dropLow = 0;
    c->skip = 1;
}

static inline void gameClockWindow(GameClock *c, int64_t now, int fps, int spare) {
    const int level = c->level, gpu = c->gpu;
    c->windows[level]++;
    c->gpuWindows += gpu;
    c->lows += fps * 100 < c->target * 95;
    gameClockDecide(c, now, fps, spare);
    c->changes += level != c->level || gpu != c->gpu;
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

// Собственный темп игры: время между новыми кадрами без нашей задержки. Если игра и сама не быстрее
// цели, придерживать ее нельзя: лишнее ожидание экрана только отнимает у нее кадры.
typedef struct {
    int64_t last;   // Прошлый новый кадр.
    int held;       // Сколько мы его задержали, мкс.
    int own;        // Среднее собственное время кадра, 0: еще неизвестно.
} GamePace;

static inline int gamePaceFast(GamePace *p, int64_t now, int period) {
    if (p->last && now > p->last) {
        // Долгая загрузка не должна надолго сбить среднее.
        const int64_t passed = now - p->last - p->held;
        const int own = passed < 0 ? 0 : passed > 2 * period ? 2 * period : (int)passed;
        p->own = p->own ? p->own + (own - p->own) / 8 : own;
    }
    p->last = now;
    p->held = 0;
    return p->own && p->own < period * 9 / 10;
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
