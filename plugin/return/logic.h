// Решает, когда открыть Horizon после игры. Без системных вызовов, проверяется на Маке.
#ifndef RETURN_LOGIC_H
#define RETURN_LOGIC_H

enum { returnDelay = 0, returnGameWait = 30000, returnRetry = 200, returnTries = 25 };

typedef enum { returnIdle, returnWaitGame, returnPlaying, returnClosed, returnOpening } ReturnState;
typedef enum { returnNothing, returnReadMark, returnOpen } ReturnAction;

typedef struct {
    int horizon, game, other; // Что сейчас запущено.
    int cancel;               // Зажата кнопка отмены.
} ReturnInput;

typedef struct {
    ReturnState state;
    int horizonSeen, tries;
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
    default:
        break;
    }
    return returnNothing;
}

#endif
