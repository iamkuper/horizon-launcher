// Решает, когда открыть Horizon после игры. Без системных вызовов, проверяется на Маке.
#ifndef RETURN_LOGIC_H
#define RETURN_LOGIC_H

// Сразу после закрытия игры система принимает запрос, но может показать только страницу Horizon
// без запуска. Паузу в 1,5 секунды закрывает черный экран.
enum { returnDelay = 1500, returnGameWait = 30000, returnRetry = 200, returnTries = 25, returnOpenWait = 30000,
       returnAgain = 1500, returnAsks = 4,
       returnWakeWait = 5000 }; // После сна список приложений может быть неполным: не спешим.

typedef enum { returnIdle, returnWaitGame, returnPlaying, returnClosed, returnOpening, returnOpened } ReturnState;
typedef enum { returnNothing, returnReadMark, returnOpen } ReturnAction;

typedef struct {
    int horizon, game, other; // Что сейчас запущено.
    int cancel;               // Зажата кнопка отмены.
    int ready; // Оболочка догрузилась: работает NPXS10079.
    int woke;  // С прошлого шага приставка спала.
} ReturnInput;

typedef struct {
    ReturnState state;
    int horizonSeen, tries;
    int asks; // Сколько принятых запросов осталось без результата.
    int waking; // Недавно проснулись, отсчет от wokeAt.
    unsigned since, wokeAt;
} ReturnLogic;

static void returnReset(ReturnLogic *r, int horizonSeen) {
    r->state = returnIdle;
    r->horizonSeen = horizonSeen;
    r->tries = 0;
}

// Horizon закрылся и оставил метку с игрой.
static void returnBegin(ReturnLogic *r, unsigned now) {
    r->state = returnWaitGame;
    r->since = now;
}

// Система приняла запрос на открытие Horizon. Некоторые игры при старте перезапускают себя:
// тогда вместо Horizon снова появится та же игра, и следить за ней надо дальше.
// Бывает и так, что запрос принят сразу после закрытия игры, а Horizon не запускается: просим снова.
static void returnAccepted(ReturnLogic *r, unsigned now) {
    r->state = returnOpened;
    r->asks++;
    r->since = now;
}

static ReturnAction returnStep(ReturnLogic *r, const ReturnInput *in, unsigned now) {
    if (in->woke) {
        r->waking = 1;
        r->wokeAt = now;
    } else if (r->waking && now - r->wokeAt >= returnWakeWait) {
        r->waking = 0;
    }
    if (r->state == returnIdle) {
        if (in->horizon) {
            r->horizonSeen = 1;
        } else if (r->horizonSeen) {
            r->horizonSeen = 0;
            return returnReadMark;
        }
        return returnNothing;
    }
    if (in->horizon) {
        returnReset(r, 1);
        return returnNothing;
    }
    if (in->game) {
        r->state = returnPlaying;
        return returnNothing;
    }
    switch (r->state) {
    case returnWaitGame:
        if (now - r->since >= returnGameWait)
            returnReset(r, 0);
        break;
    case returnPlaying:
        r->state = returnClosed;
        r->since = now;
        r->asks = 0;
        // Кнопка могла быть зажата уже в момент закрытия.
    case returnClosed:
    case returnOpening:
        if (in->other || in->cancel) {
            returnReset(r, 0);
            break;
        }
        if (r->waking)
            break;
        if (r->state == returnClosed && (int)(now - r->since) >= returnDelay) {
            r->state = returnOpening;
            r->tries = 0;
        } else if (r->state != returnOpening || now - r->since < returnRetry) {
            break;
        }
        if (r->tries++ >= returnTries) {
            returnReset(r, 0);
            break;
        }
        r->since = now;
        return returnOpen;
    case returnOpened:
        if (in->other || in->cancel || now - r->since >= returnOpenWait) {
            returnReset(r, 0);
        } else if (!r->waking && r->asks < returnAsks && now - r->since >= returnAgain) {
            r->state = returnOpening;
            r->tries = 1;
            r->since = now;
            return returnOpen;
        }
        break;
    default:
        break;
    }
    return returnNothing;
}

// Запуск Horizon вместе с приставкой. Запрос до полной загрузки оболочки вешает систему, поэтому
// ждем, пока она сама запустит служебное приложение NPXS10079. Отказ системы повторяем, а после
// согласия второй раз не просим.
enum { bootReadyLimit = 60000, bootAsks = 50, bootOpenLimit = 10000 };
typedef struct {
    int asks, done, ready, accepted;
    unsigned since;
} BootLogic;

// 1: пора просить систему открыть Horizon. elapsed: сколько работает оболочка.
static int bootStep(BootLogic *b, const ReturnInput *in, unsigned now, unsigned elapsed) {
    if (b->done)
        return 0;
    b->ready |= in->ready;
    if (in->horizon || in->game || in->other || in->cancel ||
        (b->accepted ? now - b->since >= bootOpenLimit
                     : b->asks >= bootAsks || (!b->ready && elapsed >= bootReadyLimit))) {
        b->done = 1;
        return 0;
    }
    if (!b->ready || b->accepted)
        return 0;
    b->asks++;
    return 1;
}

static void bootAccepted(BootLogic *b, unsigned now) {
    b->accepted = 1;
    b->since = now;
}

#endif
