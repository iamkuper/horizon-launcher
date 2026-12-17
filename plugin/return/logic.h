// Решает, когда открыть Horizon после игры. Без системных вызовов, проверяется на Маке.
#ifndef RETURN_LOGIC_H
#define RETURN_LOGIC_H

// Сразу после закрытия игры система принимает запрос, но может показать только страницу Horizon
// без запуска. Паузу в 1,5 секунды закрывает черный экран.
enum { returnDelay = 1500, returnGameWait = 30000, returnRetry = 200, returnTries = 25, returnOpenWait = 30000,
       returnAgain = 1500, returnAsks = 4 };

typedef enum { returnIdle, returnWaitGame, returnPlaying, returnClosed, returnOpening, returnOpened } ReturnState;
typedef enum { returnNothing, returnReadMark, returnOpen } ReturnAction;

typedef struct {
    int horizon, game, other; // Что сейчас запущено.
    int cancel;               // Зажата кнопка отмены.
} ReturnInput;

typedef struct {
    ReturnState state;
    int horizonSeen, tries;
    int asks; // Сколько принятых запросов осталось без результата.
    unsigned since;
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
        } else if (r->asks < returnAsks && now - r->since >= returnAgain) {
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

// Запуск Horizon вместе с приставкой. Пока оболочка не готова, система может потерять запрос,
// поэтому повторяем его, но останавливаемся, как только открылось любое приложение.
enum { bootAgain = 3000, bootAsks = 10 };
typedef struct {
    int asks, done;
    unsigned since;
} BootLogic;

static int bootStep(BootLogic *b, const ReturnInput *in, unsigned now) {
    if (b->done || (b->asks && now - b->since < bootAgain))
        b->done |= in->horizon || in->game || in->other || in->cancel;
    else if (in->horizon || in->game || in->other || in->cancel || b->asks >= bootAsks)
        b->done = 1;
    else {
        b->asks++;
        b->since = now;
        return 1;
    }
    return 0;
}

#endif
