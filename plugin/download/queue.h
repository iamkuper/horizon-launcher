// Список загрузок, который Horizon оставляет на время игры. Без системных вызовов, проверяется на Маке.
// Строка: файл, адрес, номер названия для меню, 1 - только от сети. Разделитель - табуляция.
#pragma once
#include "fetch.h"

enum { queueLimit = 64, queueFileLimit = 64 * 1024 };
#define QUEUE_FOLDER "ux0:data/Horizon/updates/"

typedef struct {
    const char *part, *url;
    int title, onlyPower, closed, failures;
    unsigned retryAt; // 0 - можно начинать сразу.
} QueueItem;

typedef enum { queueDone, queueLater, queueSkip, queueStop } QueueNext;

static char *queueCut(char **at, char end) {
    char *from = *at, *to = from;
    while (*to && *to != end)
        to++;
    *at = *to ? to + 1 : to;
    *to = 0;
    return from;
}

// Разбирает список на месте, text заканчивается нулем. Непонятные строки пропускает.
static int queueRead(char *text, QueueItem *items) {
    int count = 0;
    if (strcmp(queueCut(&text, '\n'), "HDL1"))
        return 0;
    while (*text && count < queueLimit) {
        char *line = queueCut(&text, '\n');
        QueueItem item;
        memset(&item, 0, sizeof item);
        item.part = queueCut(&line, '\t');
        item.url = queueCut(&line, '\t');
        item.title = (int)fetchNumber(queueCut(&line, '\t'));
        const char *power = queueCut(&line, '\t');
        const int folder = sizeof QUEUE_FOLDER - 1;
        const int length = (int)strlen(item.part);
        if (strncmp(item.part, QUEUE_FOLDER, folder) || length > 200 || length < folder + 6 ||
            strcmp(item.part + length - 5, ".part") || strchr(item.part + folder, '/') ||
            strncmp(item.url, "https://", 8) || strlen(item.url) >= fetchUrlLimit ||
            item.title < 0 || (strcmp(power, "0") && strcmp(power, "1")))
            continue;
        item.onlyPower = power[0] == '1';
        items[count++] = item;
    }
    return count;
}

// Следующая загрузка: номер, -1 - пока ждать, -2 - больше ничего не осталось.
static int queueNext(const QueueItem *items, int count, unsigned now, int power) {
    int left = 0;
    for (int i = 0; i < count; i++) {
        if (items[i].closed)
            continue;
        left = 1;
        if ((!items[i].onlyPower || power) &&
            (!items[i].retryAt || (int)(now - items[i].retryAt) >= 0))
            return i;
    }
    return left ? -1 : -2;
}

// Что делать после попытки. progressed: за нее скачано достаточно, чтобы забыть прошлые сбои.
static QueueNext queueResult(QueueItem *item, int result, int status, int progressed, unsigned now) {
    static const unsigned delays[] = {10000, 10000, 20000, 40000, 60000};
    if (result == fetchStopped)
        return queueStop;
    if (result == fetchDone) {
        item->closed = 1;
        return queueDone;
    }
    if (result == fetchNoConnection || result == fetchBroken ||
        (result == fetchBadStatus && (status == 429 || status >= 500))) {
        if (progressed)
            item->failures = 0;
        item->retryAt = now + delays[item->failures];
        if (!item->retryAt)
            item->retryAt = 1;
        if (item->failures < 4)
            item->failures++;
        return queueLater;
    }
    // Остальным займется Horizon: он умеет начать файл заново и показать ошибку.
    item->closed = 1;
    return queueSkip;
}
