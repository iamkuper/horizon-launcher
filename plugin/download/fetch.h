// Скачивание файла по HTTPS с переадресацией и докачкой. Без выделения памяти и без системных
// вызовов: соединение дает вызывающий, поэтому этот же код проверяется на Маке.
#pragma once
#include <string.h>

enum { fetchUrlLimit = 2048, fetchHeadLimit = 8192, fetchBlock = 32768, fetchRedirects = 5 };
enum {
    fetchDone = 0,
    fetchStopped = -1,  // Получатель попросил остановиться.
    fetchBadUrl = -2,
    fetchNoConnection = -3,
    fetchBadAnswer = -4,
    fetchBadStatus = -5,
    fetchBroken = -6,   // Соединение оборвалось раньше конца файла.
    fetchBadRange = -7, // Сервер не продолжил с нужного места.
};

typedef struct {
    void *context;
    int (*open)(void *context, const char *host);
    int (*read)(void *context, void *data, int size); // 0 - конец, меньше 0 - ошибка.
    int (*write)(void *context, const void *data, int size);
    void (*close)(void *context);
    int (*sink)(void *context, const void *data, int size); // Меньше 0 - остановиться.
} FetchIo;

typedef struct {
    int status, redirects;
    long long total, received; // Размер всего файла и сколько получено за этот вызов.
    char url[fetchUrlLimit], host[256];
    char head[fetchHeadLimit];
    char block[fetchBlock];
} Fetch;

static int fetchLower(int c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

// Значение заголовка или NULL. Строки заголовков уже разделены нулями.
static const char *fetchHeader(const Fetch *f, int size, const char *name) {
    const int length = (int)strlen(name);
    for (const char *line = f->head; line < f->head + size; line += strlen(line) + 1) {
        int i = 0;
        while (i < length && fetchLower(line[i]) == name[i])
            i++;
        if (i < length || line[i] != ':')
            continue;
        for (line += i + 1; *line == ' ' || *line == '\t'; line++)
            ;
        return line;
    }
    return NULL;
}

// Неотрицательное число или -1.
static long long fetchNumber(const char *text) {
    long long value = 0;
    if (!text || *text < '0' || *text > '9')
        return -1;
    for (; *text >= '0' && *text <= '9'; text++) {
        if (value > 0xFFFFFFFFFFFFLL)
            return -1;
        value = value * 10 + (*text - '0');
    }
    return value;
}

static int fetchAdd(char *to, int limit, int at, const char *text) {
    const int length = (int)strlen(text);
    if (at < 0 || at + length >= limit)
        return -1;
    memcpy(to + at, text, length + 1);
    return at + length;
}

static int fetchAsk(Fetch *f, const FetchIo *io, long long offset) {
    static const char scheme[] = "https://";
    if (strncmp(f->url, scheme, 8))
        return fetchBadUrl;
    const char *host = f->url + 8, *path = host;
    while (*path && *path != '/' && *path != '?' && *path != '#')
        path++;
    const int length = (int)(path - host);
    if (length <= 0 || length >= (int)sizeof f->host || *path != '/')
        return fetchBadUrl;
    for (const char *c = host; *c; c++)
        if (*c <= ' ' || *c == 127 || (c < path && (*c == ':' || *c == '@')))
            return fetchBadUrl;
    memcpy(f->host, host, length);
    f->host[length] = 0;
    if (io->open(io->context, f->host) < 0)
        return fetchNoConnection;
    int at = fetchAdd(f->head, fetchHeadLimit, 0, "GET ");
    at = fetchAdd(f->head, fetchHeadLimit, at, path);
    at = fetchAdd(f->head, fetchHeadLimit, at, " HTTP/1.1\r\nHost: ");
    at = fetchAdd(f->head, fetchHeadLimit, at, f->host);
    at = fetchAdd(f->head, fetchHeadLimit, at,
                  "\r\nUser-Agent: HorizonDash\r\nAccept: */*\r\nConnection: close\r\n");
    if (offset > 0) {
        char digits[24];
        int i = sizeof digits - 1;
        digits[i] = 0;
        for (long long rest = offset; rest; rest /= 10)
            digits[--i] = (char)('0' + rest % 10);
        at = fetchAdd(f->head, fetchHeadLimit, at, "Range: bytes=");
        at = fetchAdd(f->head, fetchHeadLimit, at, digits + i);
        at = fetchAdd(f->head, fetchHeadLimit, at, "-\r\n");
    }
    at = fetchAdd(f->head, fetchHeadLimit, at, "\r\n");
    if (at < 0)
        return fetchBadUrl;
    for (int sent = 0; sent < at;) {
        const int part = io->write(io->context, f->head + sent, at - sent);
        if (part <= 0)
            return fetchBroken;
        sent += part;
    }
    return 0;
}

// Один запрос. Возвращает 1, если нужно перейти по новому адресу в f->url.
static int fetchOnce(Fetch *f, const FetchIo *io, long long offset) {
    int result = fetchAsk(f, io, offset);
    if (result < 0)
        return result;
    int size = 0, end = 0;
    while (!end) {
        if (size == fetchHeadLimit)
            return fetchBadAnswer;
        const int part = io->read(io->context, f->head + size, fetchHeadLimit - size);
        if (part <= 0)
            return fetchBroken;
        const int from = size > 3 ? size - 3 : 0;
        size += part;
        for (int i = from; i + 4 <= size && !end; i++)
            if (!memcmp(f->head + i, "\r\n\r\n", 4))
                end = i + 4;
    }
    const int extra = size - end;
    memcpy(f->block, f->head + end, extra);
    for (int i = 0; i < end; i++)
        if (f->head[i] == '\r' || f->head[i] == '\n')
            f->head[i] = 0;
    if (strncmp(f->head, "HTTP/1.", 7) || strlen(f->head) < 12)
        return fetchBadAnswer;
    f->status = (int)fetchNumber(f->head + 9);
    if (f->status == 301 || f->status == 302 || f->status == 303 || f->status == 307 ||
        f->status == 308) {
        const char *next = fetchHeader(f, end, "location");
        if (!next || strlen(next) >= fetchUrlLimit)
            return fetchBadAnswer;
        if (*next == '/' && next[1] != '/') {
            int at = fetchAdd(f->url, fetchUrlLimit, 0, "https://");
            at = fetchAdd(f->url, fetchUrlLimit, at, f->host);
            return fetchAdd(f->url, fetchUrlLimit, at, next) < 0 ? fetchBadAnswer : 1;
        }
        memcpy(f->url, next, strlen(next) + 1);
        return 1;
    }
    if (f->status == 416 && offset > 0) {
        // Файл мог быть скачан целиком еще в прошлый раз.
        const char *range = fetchHeader(f, end, "content-range");
        if (range && !strncmp(range, "bytes */", 8) && fetchNumber(range + 8) == offset) {
            f->total = offset;
            return fetchDone;
        }
    }
    if (f->status != 200 && f->status != 206)
        return fetchBadStatus;
    const long long length = fetchNumber(fetchHeader(f, end, "content-length"));
    if (length < 0 || fetchHeader(f, end, "transfer-encoding"))
        return fetchBadAnswer;
    if (offset > 0) {
        const char *range = fetchHeader(f, end, "content-range");
        if (f->status != 206 || !range || strncmp(range, "bytes ", 6) ||
            fetchNumber(range + 6) != offset)
            return fetchBadRange;
    } else if (f->status != 200) {
        return fetchBadRange;
    }
    f->total = offset + length;
    int ready = extra;
    while (f->received < length) {
        if (!ready)
            ready = io->read(io->context, f->block, fetchBlock);
        if (ready <= 0)
            return fetchBroken;
        if (ready > length - f->received)
            ready = (int)(length - f->received);
        if (io->sink(io->context, f->block, ready) < 0)
            return fetchStopped;
        f->received += ready;
        ready = 0;
    }
    return fetchDone;
}

static int fetchFile(Fetch *f, const FetchIo *io, const char *url, long long offset) {
    f->status = f->redirects = 0;
    f->total = f->received = 0;
    if (strlen(url) >= fetchUrlLimit)
        return fetchBadUrl;
    memcpy(f->url, url, strlen(url) + 1);
    for (;;) {
        const int result = fetchOnce(f, io, offset);
        io->close(io->context);
        if (result != 1)
            return result;
        if (++f->redirects > fetchRedirects)
            return fetchBadAnswer;
    }
}
