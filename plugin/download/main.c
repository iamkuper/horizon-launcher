// Horizon Download: докачивает очередь Horizon, пока он закрыт, а запущена игра. Horizon оставляет
// список файлов, плагин продолжает их с того же места и рядом с готовым кладет метку .done.
// Когда Horizon открывается снова, плагин закрывает файл и убирает download.lock.
// SELECT при включении приставки или файл download.off отключают плагин.
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psp2/appmgr.h>
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/rng.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <psp2/power.h>
#include <psp2/sysmodule.h>
#include <taihen.h>

#include "../../build_vita/roots.h"
#include "queue.h"
#include "status.h"

#define FOLDER "ux0:data/Horizon"
#define LIST FOLDER "/download.list" // Пишет и удаляет Horizon.
#define LOCK FOLDER "/download.lock" // Есть, пока плагин работает с файлами.
#define OFF FOLDER "/download.off"
#define LOGGING FOLDER "/log.enable" // Пустой файл включает журналы.
#define LOG FOLDER "/download.log"
#define HORIZON "VLCH00001"

enum {
    heapSize = 1024 * 1024, // Берется только на время загрузок.
    netSize = 128 * 1024,
    stackSize = 96 * 1024,
    storeSize = 128 * 1024, // На карту пишем крупными кусками: так заметно быстрее.
    priority = 180,         // Ниже обычных потоков оболочки.
    skipWindow = 5000,
    startAfter = 3000,      // Игра сама много читает с карты при запуске.
    silenceLimit = 15000,
    progressEnough = 256 * 1024,
    notInit = (int)0x804101C8,
    netAgain = (int)0x80410123,
    netProgress = (int)0x80410124,
    netAlready = (int)0x80410125,
    netConnected = (int)0x80410138,
    netTimeout = (int)0x8041013C,
};

extern SceClibMspace heapSpace;
extern unsigned heapUsed, heapPeak, heapFailed;

static volatile int running = 1;
static int logging;
static SceUID worker = -1;

static struct {
    mbedtls_ssl_config config;
    mbedtls_x509_crt roots;
    mbedtls_ssl_context ssl;
    int socket, opened, netError, refused, diskError;
    SceUID file;
    char *buffer;
    int filled;
    long long stored, offset; // Сколько байт файла есть вместе с буфером и с чего начали.
    unsigned rateAt;
    long long rateFrom;
    int rate; // Байт в секунду.
} net;
void *calloc(size_t count, size_t size);
void free(void *data);
static Fetch *fetch;
static volatile DownloadStatus shown = {-1, -1, -1};

void horizonDownloadStatus(DownloadStatus *status) {
    status->load = shown.load;
    status->percent = shown.percent;
    status->left = shown.left;
}

static unsigned ticks(void) {
    return (unsigned)(sceKernelGetProcessTimeWide() / 1000);
}

static int exists(const char *path) {
    SceIoStat stat;
    return sceIoGetstat(path, &stat) >= 0;
}

static void writeText(const char *path, const char *text, int flags) {
    SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | flags, 0666);
    if (fd < 0)
        return;
    sceIoWrite(fd, text, sceClibStrnlen(text, 512));
    sceIoSyncByFd(fd, 0);
    sceIoClose(fd);
}

static void note(const char *text, int value) {
    if (!logging)
        return;
    char line[160];
    sceClibSnprintf(line, sizeof line, "%u %s %d 0x%08X\n", ticks(), text, value, value);
    writeText(LOG, line, SCE_O_APPEND);
}

static void noteText(const char *text, const char *value) {
    if (!logging)
        return;
    char line[256];
    sceClibSnprintf(line, sizeof line, "%u %s %s\n", ticks(), text, value ? value : "-");
    writeText(LOG, line, SCE_O_APPEND);
}

static int skipHeld(void) {
    SceCtrlData pad;
    sceClibMemset(&pad, 0, sizeof pad);
    return sceCtrlPeekBufferPositive(0, &pad, 1) > 0 && (pad.buttons & SCE_CTRL_SELECT);
}

static int horizonRunning(void) {
    SceInt32 ids[16];
    const int count = sceAppMgrGetRunningAppIdListForShell(ids, 16);
    for (int i = 0; i < count && i < 16; i++) {
        char name[64];
        SceUID pid = sceAppMgrGetProcessIdByAppIdForShell(ids[i]);
        sceClibMemset(name, 0, sizeof name);
        if (pid > 0 && sceAppMgrGetNameById(pid, name) >= 0 &&
            !sceClibStrncmp(name, HORIZON, 10))
            return 1;
    }
    return 0;
}

// Пора ли отдавать файлы: Horizon открылся или плагин выгружают.
static int released(void) {
    static unsigned checked;
    static int result;
    const unsigned now = ticks();
    if (!running)
        return 1;
    if (now - checked >= 500) {
        checked = now;
        result = horizonRunning();
    }
    return result;
}

static int randomBytes(void *context, unsigned char *to, size_t size) {
    (void)context;
    while (size) {
        const size_t part = size > 64 ? 64 : size;
        if (sceKernelGetRandomNumber(to, part) < 0)
            return -1;
        to += part;
        size -= part;
    }
    return 0;
}

// Ждет сеть короткими отрезками, чтобы быстро отпустить файл, когда откроется Horizon.
static int transfer(void *data, size_t size, int sending) {
    const unsigned from = ticks();
    for (;;) {
        if (released())
            return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
        const int result = sending ? sceNetSend(net.socket, data, size, 0)
                                   : sceNetRecv(net.socket, data, size, 0);
        if (result >= 0)
            return result;
        net.netError = result;
        if ((result != netAgain && result != netTimeout) || ticks() - from >= silenceLimit)
            return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
        sceKernelDelayThread(10 * 1000);
    }
}

static int socketSend(void *context, const unsigned char *data, size_t size) {
    (void)context;
    return transfer((void *)data, size, 1);
}

static int socketReceive(void *context, unsigned char *data, size_t size) {
    (void)context;
    return transfer(data, size, 0);
}

static void closeHost(void *context) {
    (void)context;
    if (net.opened)
        mbedtls_ssl_free(&net.ssl);
    net.opened = 0;
    if (net.socket >= 0)
        sceNetSocketClose(net.socket);
    net.socket = -1;
}

static int openHost(void *context, const char *host) {
    (void)context;
    SceNetInAddr address;
    sceClibMemset(&address, 0, sizeof address);
    const int resolver = sceNetResolverCreate("horizon_dns", NULL, 0);
    int result = resolver;
    if (resolver >= 0) {
        result = sceNetResolverStartNtoa(resolver, host, &address, 2000000, 2, 0);
        sceNetResolverDestroy(resolver);
    }
    if (result < 0) {
        note("dns", result);
        return -1;
    }
    net.socket = sceNetSocket("horizon_download", SCE_NET_AF_INET, SCE_NET_SOCK_STREAM, 0);
    if (net.socket < 0) {
        note("socket", net.socket);
        return -1;
    }
    int timeout = 1000000, quick = 1;
    sceNetSetsockopt(net.socket, SCE_NET_SOL_SOCKET, SCE_NET_SO_RCVTIMEO, &timeout, sizeof timeout);
    sceNetSetsockopt(net.socket, SCE_NET_SOL_SOCKET, SCE_NET_SO_SNDTIMEO, &timeout, sizeof timeout);
    SceNetSockaddrIn to;
    sceClibMemset(&to, 0, sizeof to);
    to.sin_len = sizeof to;
    to.sin_family = SCE_NET_AF_INET;
    to.sin_port = sceNetHtons(443);
    to.sin_addr = address;
    sceNetSetsockopt(net.socket, SCE_NET_SOL_SOCKET, SCE_NET_SO_NBIO, &quick, sizeof quick);
    const unsigned from = ticks();
    for (;;) {
        result = sceNetConnect(net.socket, (SceNetSockaddr *)&to, sizeof to);
        if (result == netConnected)
            result = 0;
        if ((result != netProgress && result != netAlready && result != netAgain) || released() ||
            ticks() - from >= silenceLimit)
            break;
        sceKernelDelayThread(50 * 1000);
    }
    quick = 0;
    sceNetSetsockopt(net.socket, SCE_NET_SOL_SOCKET, SCE_NET_SO_NBIO, &quick, sizeof quick);
    if (result < 0) {
        note("connect", result);
        return -1;
    }
    mbedtls_ssl_init(&net.ssl);
    net.opened = 1;
    result = mbedtls_ssl_setup(&net.ssl, &net.config);
    if (!result)
        result = mbedtls_ssl_set_hostname(&net.ssl, host);
    if (!result) {
        mbedtls_ssl_set_bio(&net.ssl, NULL, socketSend, socketReceive, NULL);
        result = mbedtls_ssl_handshake(&net.ssl);
    }
    if (result) {
        noteText("handshake failed", host);
        note("tls", result);
        note("net error", net.netError);
        if (result == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) {
            note("certificate flags", (int)mbedtls_ssl_get_verify_result(&net.ssl));
            net.refused = 1;
        }
        note("heap failures", heapFailed);
        return -1;
    }
    return 0;
}

static int readHost(void *context, void *data, int size) {
    (void)context;
    const int result = mbedtls_ssl_read(&net.ssl, data, size);
    if (result == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY)
        return 0;
    if (result < 0)
        note("read", result);
    return result;
}

static int writeHost(void *context, const void *data, int size) {
    (void)context;
    const int result = mbedtls_ssl_write(&net.ssl, data, size);
    if (result < 0)
        note("write", result);
    return result;
}

static void showProgress(void) {
    const unsigned now = ticks(), passed = now - net.rateAt;
    if (passed >= 5000) {
        const int rate = (int)((net.stored - net.rateFrom) * 1000 / passed);
        net.rate = net.rate ? (net.rate * 2 + rate) / 3 : rate;
        net.rateAt = now;
        net.rateFrom = net.stored;
    }
    const long long total = fetch->total;
    shown.percent = total > 0 ? (int)(net.stored * 100 / total) : -1;
    shown.left = total > 0 && net.rate > 0 ? (int)((total - net.stored) / net.rate / 60) : -1;
}

static int flush(void) {
    for (int done = 0; done < net.filled;) {
        const int part = sceIoWrite(net.file, net.buffer + done, net.filled - done);
        if (part <= 0) {
            note("disk", part);
            net.diskError = 1;
            return -1;
        }
        done += part;
    }
    net.filled = 0;
    return 0;
}

static int store(void *context, const void *data, int size) {
    (void)context;
    if (released())
        return -1;
    const char *from = data;
    while (size) {
        const int part = size < storeSize - net.filled ? size : storeSize - net.filled;
        sceClibMemcpy(net.buffer + net.filled, from, part);
        net.filled += part;
        net.stored += part;
        from += part;
        size -= part;
        if (net.filled == storeSize && flush() < 0)
            return -1;
    }
    showProgress();
    return 0;
}

static int prepareNet(void) {
    uintptr_t found = 0;
    if (taiGetModuleExportFunc("SceNet", 0x6BF8B2A2, 0xF084FCE3, &found) < 0) {
        note("net module", sceSysmoduleLoadModule(SCE_SYSMODULE_NET));
        if (taiGetModuleExportFunc("SceNet", 0x6BF8B2A2, 0xF084FCE3, &found) < 0) {
            note("net missing", -1);
            return -1;
        }
    }
    const int state = sceNetShowNetstat();
    if (state == notInit) {
        // Память остается занятой до выключения: сетью могла начать пользоваться сама оболочка.
        void *memory = NULL;
        const SceUID block = sceKernelAllocMemBlock(
            "horizon_net", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, netSize, NULL);
        if (block < 0 || sceKernelGetMemBlockBase(block, &memory) < 0)
            return -1;
        SceNetInitParam param = {memory, netSize, 0};
        const int result = sceNetInit(&param);
        note("net init", result);
        return result;
    }
    return 0;
}

static int prepareTls(void) {
    mbedtls_ssl_config_init(&net.config);
    mbedtls_x509_crt_init(&net.roots);
    const unsigned char *data = rootData;
    int parsed = 0;
    for (unsigned i = 0; i < sizeof rootSizes / sizeof *rootSizes; data += rootSizes[i++])
        parsed += !mbedtls_x509_crt_parse_der_nocopy(&net.roots, data, rootSizes[i]);
    note("certificates", parsed);
    const int result = mbedtls_ssl_config_defaults(&net.config, MBEDTLS_SSL_IS_CLIENT,
                                                   MBEDTLS_SSL_TRANSPORT_STREAM,
                                                   MBEDTLS_SSL_PRESET_DEFAULT);
    if (result)
        return result;
    mbedtls_ssl_conf_rng(&net.config, randomBytes, NULL);
    mbedtls_ssl_conf_ca_chain(&net.config, &net.roots, NULL);
    mbedtls_ssl_conf_authmode(&net.config, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_min_tls_version(&net.config, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_max_tls_version(&net.config, MBEDTLS_SSL_VERSION_TLS1_2);
    return 0;
}

static int download(QueueItem *item) {
    static const FetchIo io = {NULL, openHost, readHost, writeHost, closeHost, store};
    SceIoStat stat;
    sceClibMemset(&stat, 0, sizeof stat);
    net.offset = sceIoGetstat(item->part, &stat) >= 0 ? stat.st_size : 0;
    net.stored = net.rateFrom = net.offset;
    net.filled = net.refused = net.rate = 0;
    net.rateAt = ticks();
    net.file = sceIoOpen(item->part, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
    if (net.file < 0) {
        note("open file", net.file);
        net.diskError = 1;
        return queueStop;
    }
    shown.percent = shown.left = -1;
    shown.load = item->title;
    const unsigned began = ticks();
    int result = fetchFile(fetch, &io, item->url, net.offset);
    const long long received = net.stored - net.offset;
    if (!net.diskError)
        flush();
    if (sceIoClose(net.file) < 0)
        net.diskError = 1;
    shown.left = -1;
    char line[200];
    const unsigned spent = ticks() - began;
    sceClibSnprintf(line, sizeof line, "%s result %d http %d from %u KB got %u KB in %u ms",
                    item->part + sizeof QUEUE_FOLDER - 1, result, fetch->status,
                    (unsigned)(net.offset / 1024), (unsigned)(received / 1024), spent);
    noteText("file", line);
    if (net.diskError || released())
        result = result == fetchDone && !net.diskError ? result : fetchStopped;
    else if (net.refused)
        result = fetchBadAnswer;
    const QueueNext next = queueResult(item, result, fetch->status, received >= progressEnough, ticks());
    if (next == queueDone) {
        // Метка подтверждает, что файл полный: размер и адрес, с которого он скачан.
        char path[256];
        sceClibSnprintf(path, sizeof path, "%s.done", item->part);
        const SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
        if (fd >= 0) {
            char digits[24];
            int at = sizeof digits;
            digits[--at] = '\n';
            for (long long rest = net.stored; rest || at == sizeof digits - 1; rest /= 10)
                digits[--at] = (char)('0' + rest % 10);
            sceIoWrite(fd, digits + at, sizeof digits - at);
            sceIoWrite(fd, item->url, strlen(item->url));
            sceIoWrite(fd, "\n", 1);
            sceIoSyncByFd(fd, 0);
            sceIoClose(fd);
        }
    }
    return next;
}

// Возвращает 0, если файлы забирает Horizon. Иначе список больше не нужен.
static int process(char *list) {
    static QueueItem items[queueLimit];
    const SceUID fd = sceIoOpen(LIST, SCE_O_RDONLY, 0);
    if (fd < 0)
        return 1;
    const int size = sceIoRead(fd, list, queueFileLimit - 1);
    sceIoClose(fd);
    list[size > 0 ? size : 0] = 0;
    const int count = queueRead(list, items);
    note("downloads", count);
    if (!count)
        return 1;
    if (prepareNet() < 0)
        return 1;
    const int result = prepareTls();
    if (result)
        note("tls", result);
    int handed = 0;
    while (!result && !net.diskError && !(handed = released())) {
        const int next = queueNext(items, count, ticks(), scePowerIsPowerOnline() > 0);
        if (next == -2)
            break;
        if (next < 0)
            sceKernelDelayThread(500 * 1000);
        else if (download(&items[next]) == queueStop && !net.diskError) {
            handed = 1;
            break;
        }
    }
    shown.load = -1;
    mbedtls_x509_crt_free(&net.roots);
    mbedtls_ssl_config_free(&net.config);
    return !handed;
}

static void session(void) {
    void *memory = NULL;
    const SceUID block = sceKernelAllocMemBlock("horizon_download",
                                                SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, heapSize, NULL);
    if (block < 0 || sceKernelGetMemBlockBase(block, &memory) < 0) {
        note("heap", block);
        if (block >= 0)
            sceKernelFreeMemBlock(block);
        sceIoRemove(LIST);
        return;
    }
    heapSpace = sceClibMspaceCreate(memory, heapSize);
    heapUsed = heapPeak = heapFailed = 0;
    sceClibMemset(&net, 0, sizeof net);
    net.socket = -1;
    fetch = calloc(1, sizeof *fetch);
    net.buffer = calloc(1, storeSize);
    char *list = calloc(1, queueFileLimit);
    if (fetch && net.buffer && list) {
        // Сначала метка, потом проверка: Horizon удаляет список раньше, чем смотрит на метку.
        writeText(LOCK, "1", SCE_O_TRUNC);
        if (exists(LOCK) && !horizonRunning() && process(list))
            sceIoRemove(LIST);
        sceIoRemove(LOCK);
    } else {
        sceIoRemove(LIST);
    }
    note("heap peak", heapPeak);
    free(list);
    free(net.buffer);
    free(fetch);
    fetch = NULL;
    sceClibMspaceDestroy(heapSpace);
    heapSpace = NULL;
    sceKernelFreeMemBlock(block);
}

static int work(SceSize size, void *data) {
    (void)size;
    (void)data;
    const unsigned started = ticks();
    while (running && ticks() - started < skipWindow) {
        if (skipHeld()) {
            note("skipped by button", 0);
            return 0;
        }
        sceKernelDelayThread(50 * 1000);
    }
    sceKernelChangeThreadPriority(sceKernelGetThreadId(), priority);
    int seen = 0;
    while (running) {
        if (horizonRunning()) {
            seen = 1;
        } else if (seen) {
            seen = 0;
            if (exists(LIST)) {
                for (int i = 0; i < startAfter / 100 && running && !released(); i++)
                    sceKernelDelayThread(100 * 1000);
                session();
                // Horizon уже мог открыться и снова закрыться по новой игре.
                seen = horizonRunning() || exists(LIST);
            }
        }
        sceKernelDelayThread(1000 * 1000);
    }
    return 0;
}

void _start() __attribute__((weak, alias("module_start")));
int module_start(SceSize size, const void *data) {
    (void)size;
    (void)data;
    // Остатки прошлого включения: незаконченное подберет сам Horizon.
    sceIoRemove(LOCK);
    sceIoRemove(LIST);
    if (skipHeld() || exists(OFF))
        return SCE_KERNEL_START_NO_RESIDENT;
    logging = exists(LOGGING);
    if (logging)
        writeText(LOG, "Horizon Download 1\n", SCE_O_TRUNC);
    else
        sceIoRemove(LOG);
    worker = sceKernelCreateThread("horizon_download", work, 0x10000100, stackSize, 0, 0, NULL);
    if (worker < 0 || sceKernelStartThread(worker, 0, NULL) < 0) {
        if (worker >= 0)
            sceKernelDeleteThread(worker);
        return SCE_KERNEL_START_NO_RESIDENT;
    }
    return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize size, const void *data) {
    (void)size;
    (void)data;
    running = 0;
    if (worker >= 0) {
        sceKernelWaitThreadEnd(worker, NULL, NULL);
        sceKernelDeleteThread(worker);
    }
    return SCE_KERNEL_STOP_SUCCESS;
}
