// Проверка plugin/download/fetch.h: сначала подставные ответы, затем, с аргументом --net,
// настоящий GitHub через openssl s_client.
#include "../plugin/download/queue.h"
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static Fetch f;
static const char *answers[8];
static int turn, at, step, live, fd = -1;
static pid_t child;
static char asked[16384], got[8 << 20];
static long long have, stopAt;

static int openIt(void *c, const char *host) {
    (void)c;
    at = 0;
    asked[0] = 0;
    if (!live)
        return answers[turn] ? 0 : -1;
    int pair[2];
    char where[300];
    snprintf(where, sizeof where, "%s:443", host);
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    if (!(child = fork())) {
        dup2(pair[1], 0);
        dup2(pair[1], 1);
        close(pair[0]);
        close(pair[1]);
        freopen("/dev/null", "w", stderr);
        execlp("openssl", "openssl", "s_client", "-quiet", "-connect", where, "-servername", host,
               (char *)0);
        _exit(1);
    }
    close(pair[1]);
    fd = pair[0];
    return 0;
}
static int readIt(void *c, void *data, int size) {
    (void)c;
    if (live)
        return (int)read(fd, data, size);
    int left = (int)strlen(answers[turn]) - at;
    if (size > step)
        size = step;
    if (size > left)
        size = left;
    memcpy(data, answers[turn] + at, size);
    at += size;
    return size;
}
static int writeIt(void *c, const void *data, int size) {
    (void)c;
    if (live)
        return (int)write(fd, data, size);
    strncat(asked, data, size);
    return size;
}
static void closeIt(void *c) {
    (void)c;
    turn++;
    if (fd >= 0) {
        close(fd);
        kill(child, SIGTERM);
        waitpid(child, NULL, 0);
        fd = -1;
    }
}
static int sinkIt(void *c, const void *data, int size) {
    (void)c;
    if (stopAt && have >= stopAt)
        return -1;
    assert(have + size <= (long long)sizeof got);
    memcpy(got + have, data, size);
    have += size;
    return 0;
}
static const FetchIo io = {NULL, openIt, readIt, writeIt, closeIt, sinkIt};

static int run(const char *url, long long offset, const char *a, const char *b) {
    memset(answers, 0, sizeof answers);
    answers[0] = a;
    answers[1] = b;
    turn = 0;
    have = 0;
    return fetchFile(&f, &io, url, offset);
}

static void testQueue(void) {
    static char text[] =
        "HDL1\n"
        "ux0:data/Horizon/updates/A.part\thttps://a/1\t0\t0\n"
        "ux0:data/Horizon/updates/../A.part\thttps://a/1\t0\t0\n"
        "ux0:app/A.part\thttps://a/1\t0\t0\n"
        "ux0:data/Horizon/updates/B.part\thttp://a/1\t0\t0\n"
        "broken\n\n"
        "ux0:data/Horizon/updates/C.data.part\thttps://a/3\t1\t1\n"
        "ux0:data/Horizon/updates/D.part\thttps://a/4\t2";
    static char other[] = "HDL2\nux0:data/Horizon/updates/A.part\thttps://a/1\t0\t0\n";
    QueueItem q[queueLimit];
    assert(queueRead(other, q) == 0 && queueRead(text, q) == 2);
    assert(!strcmp(q[1].url, "https://a/3") && q[1].title == 1 && q[1].onlyPower && !q[0].onlyPower);
    for (int pass = 0; pass < 2; pass++) {
        unsigned now = pass ? 0xFFFFE000u : 5;
        q[0].closed = q[1].closed = q[0].failures = q[0].retryAt = 0;
        assert(queueNext(q, 2, now, 0) == 0);
        assert(queueResult(&q[0], fetchBroken, 200, 0, now) == queueLater);
        assert(queueNext(q, 2, now, 0) == -1 && queueNext(q, 2, now, 1) == 1);
        now += 10000;
        assert(queueNext(q, 2, now, 0) == 0);
        for (int i = 0; i < 20; i++)
            queueResult(&q[0], fetchNoConnection, 0, 0, now);
        assert(queueNext(q, 2, now + 59000, 0) == -1 && queueNext(q, 2, now + 60000, 0) == 0);
        assert(queueResult(&q[0], fetchBadStatus, 503, 1, now) == queueLater && q[0].failures == 1);
        assert(queueResult(&q[0], fetchStopped, 200, 1, now) == queueStop && !q[0].closed);
        assert(queueResult(&q[0], fetchDone, 200, 1, now) == queueDone);
        assert(queueResult(&q[1], fetchBadStatus, 404, 0, now) == queueSkip);
        assert(queueNext(q, 2, now, 1) == -2);
    }
}

int main(int argc, char **argv) {
    testQueue();
    const char *u = "https://a.test/x?y=1";
    for (step = 1; step < 200; step += 13) {
        assert(run(u, 0, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello", 0) == fetchDone);
        assert(have == 5 && !memcmp(got, "hello", 5) && f.total == 5);
        assert(strstr(asked, "GET /x?y=1 HTTP/1.1\r\nHost: a.test\r\n") && !strstr(asked, "Range"));
        assert(run(u, 0, "HTTP/1.1 302 F\r\nlocation: https://b.test/z\r\n\r\n",
                   "HTTP/1.1 200 OK\r\ncontent-length:2\r\n\r\nok") == fetchDone);
        assert(f.redirects == 1 && !strcmp(f.host, "b.test"));
        assert(run(u, 0, "HTTP/1.1 302 F\r\nLocation: /q\r\n\r\n",
                   "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n") == fetchDone);
        assert(!strcmp(f.url, "https://a.test/q"));
        assert(run(u, 1234567, "HTTP/1.1 206 P\r\nContent-Length: 3\r\nContent-Range: bytes 1234567-1234569/1234570\r\n\r\nabc", 0) == fetchDone);
        assert(f.total == 1234570 && strstr(asked, "Range: bytes=1234567-\r\n"));
        assert(run(u, 5, "HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nabc", 0) == fetchBadRange);
        assert(run(u, 5, "HTTP/1.1 206 P\r\nContent-Length: 3\r\nContent-Range: bytes 6-8/9\r\n\r\nabc", 0) == fetchBadRange);
        assert(run(u, 0, "HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\nabc", 0) == fetchBroken);
        assert(run(u, 0, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n", 0) == fetchBadAnswer);
        assert(run(u, 0, "HTTP/1.1 404 N\r\nContent-Length: 0\r\n\r\n", 0) == fetchBadStatus);
        assert(run(u, 0, "HTTP/1.1 302 F\r\nLocation: http://b.test/z\r\n\r\n", 0) == fetchBadUrl);
        assert(run(u, 9, "HTTP/1.1 416 R\r\nContent-Range: bytes */9\r\n\r\n", 0) == fetchDone);
        assert(f.total == 9 && !have);
        assert(run(u, 9, "HTTP/1.1 416 R\r\nContent-Range: bytes */8\r\n\r\n", 0) == fetchBadStatus);
        assert(run(u, 0, "garbage\r\n\r\n", 0) == fetchBadAnswer);
        assert(run(u, 0, "", 0) == fetchBroken);
    }
    assert(run("https://a.test", 0, 0, 0) == fetchBadUrl);
    assert(run("https://u@a.test/", 0, 0, 0) == fetchBadUrl);
    char *big = malloc(20000);
    memset(big, 'a', 19999);
    big[19999] = 0;
    memcpy(big, "HTTP/1.1 200", 12);
    step = 1000;
    assert(run(u, 0, big, 0) == fetchBadAnswer);
    free(big);
    puts("fetch: PASS");
    if (argc == 4 && !strcmp(argv[1], "--net")) {
        signal(SIGPIPE, SIG_IGN);
        live = 1;
        have = 0;
        stopAt = 1 << 20;
        assert(fetchFile(&f, &io, argv[2], 0) == fetchStopped);
        const long long first = have;
        stopAt = 0;
        const int result = fetchFile(&f, &io, argv[2], first);
        printf("resume at %lld: result %d status %d redirects %d total %lld\n", first, result,
               f.status, f.redirects, f.total);
        assert(result == fetchDone && have == f.total);
        FILE *out = fopen(argv[3], "wb");
        fwrite(got, 1, have, out);
        fclose(out);
    }
}
