// Horizon Download, проба: один раз за включение скачивает файл с GitHub, пока запущена игра, и
// пишет замеры в журнал. Нужна, чтобы узнать, годится ли системная оболочка для фоновых загрузок.
// Работает, только если есть файл download-probe.txt. SELECT при включении отключает плагин.
#include <mbedtls/sha256.h>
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
#include <psp2/sysmodule.h>
#include <taihen.h>

#include "../../build_vita/roots.h"
#include "fetch.h"

#define FOLDER "ux0:data/Horizon"
#define ASK FOLDER "/download-probe.txt"
#define STARTING FOLDER "/download.starting" // Остался после сбоя: больше не запускаемся.
#define LOG FOLDER "/download.log"
#define TARGET FOLDER "/download-probe.bin"
#define HORIZON "VLCH00001"
#define URL "https://github.com/iamkuper/horizon-launcher/releases/download/v0.8.8/Horizon.vpk"

enum {
    heapSize = 1024 * 1024,
    netSize = 128 * 1024,
    stackSize = 96 * 1024,
    priority = 180, // Ниже обычных потоков оболочки.
    skipWindow = 5000,
    playBefore = 20000, // Игра должна поработать до начала загрузки.
    rounds = 5,
    cutAt = 1500000, // Здесь первая загрузка обрывается и продолжается новым соединением.
    notInit = (int)0x804101C8,
};

extern SceClibMspace heapSpace;
extern unsigned heapUsed, heapPeak, heapFailed;

static volatile int running = 1;
static SceUID worker = -1;

static struct {
    mbedtls_ssl_config config;
    mbedtls_x509_crt roots;
    mbedtls_ssl_context ssl;
    mbedtls_sha256_context sha;
    int socket, opened, netError;
    SceUID file;
    long long stored, stopAt;
    unsigned netMs, diskMs, slowest, handshakeMs;
} net;
static Fetch fetch;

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
    char line[160];
    sceClibSnprintf(line, sizeof line, "%u %s %d 0x%08X\n", ticks(), text, value, value);
    writeText(LOG, line, SCE_O_APPEND);
}

static void noteText(const char *text, const char *value) {
    char line[256];
    sceClibSnprintf(line, sizeof line, "%u %s %s\n", ticks(), text, value ? value : "-");
    writeText(LOG, line, SCE_O_APPEND);
}

static void noteMemory(const char *text) {
    SceKernelFreeMemorySizeInfo info;
    sceClibMemset(&info, 0, sizeof info);
    info.size = sizeof info;
    const int result = sceKernelGetFreeMemorySize(&info);
    note(text, result < 0 ? result : info.size_user / 1024);
}

static int skipHeld(void) {
    SceCtrlData pad;
    sceClibMemset(&pad, 0, sizeof pad);
    return sceCtrlPeekBufferPositive(0, &pad, 1) > 0 && (pad.buttons & SCE_CTRL_SELECT);
}

// Запущена ли игра: не системное приложение и не Horizon.
static int playing(void) {
    SceInt32 ids[16];
    int count = sceAppMgrGetRunningAppIdListForShell(ids, 16);
    for (int i = 0; i < count && i < 16; i++) {
        char name[64];
        SceUID pid = sceAppMgrGetProcessIdByAppIdForShell(ids[i]);
        sceClibMemset(name, 0, sizeof name);
        if (pid > 0 && sceAppMgrGetNameById(pid, name) >= 0 && name[0] &&
            sceClibStrncmp(name, HORIZON, 10) && sceClibStrncmp(name, "NPXS", 4))
            return 1;
    }
    return 0;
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

static int socketSend(void *context, const unsigned char *data, size_t size) {
    (void)context;
    const int result = running ? sceNetSend(net.socket, data, size, 0) : -1;
    if (result < 0)
        net.netError = result;
    return result < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : result;
}

static int socketReceive(void *context, unsigned char *data, size_t size) {
    (void)context;
    const int result = running ? sceNetRecv(net.socket, data, size, 0) : -1;
    if (result < 0)
        net.netError = result;
    return result < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : result;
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
    noteText("host", host);
    SceNetInAddr address;
    sceClibMemset(&address, 0, sizeof address);
    const int resolver = sceNetResolverCreate("horizon_dns", NULL, 0);
    int result = resolver;
    if (resolver >= 0) {
        result = sceNetResolverStartNtoa(resolver, host, &address, 5000000, 3, 0);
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
    int timeout = 15000000;
    sceNetSetsockopt(net.socket, SCE_NET_SOL_SOCKET, SCE_NET_SO_RCVTIMEO, &timeout, sizeof timeout);
    sceNetSetsockopt(net.socket, SCE_NET_SOL_SOCKET, SCE_NET_SO_SNDTIMEO, &timeout, sizeof timeout);
    SceNetSockaddrIn to;
    sceClibMemset(&to, 0, sizeof to);
    to.sin_len = sizeof to;
    to.sin_family = SCE_NET_AF_INET;
    to.sin_port = sceNetHtons(443);
    to.sin_addr = address;
    result = sceNetConnect(net.socket, (SceNetSockaddr *)&to, sizeof to);
    if (result < 0) {
        note("connect", result);
        return -1;
    }
    const unsigned began = ticks();
    mbedtls_ssl_init(&net.ssl);
    net.opened = 1;
    result = mbedtls_ssl_setup(&net.ssl, &net.config);
    if (!result)
        result = mbedtls_ssl_set_hostname(&net.ssl, host);
    if (!result) {
        mbedtls_ssl_set_bio(&net.ssl, NULL, socketSend, socketReceive, NULL);
        result = mbedtls_ssl_handshake(&net.ssl);
    }
    net.handshakeMs = ticks() - began;
    note("handshake ms", net.handshakeMs);
    if (result) {
        note("handshake failed", result);
        note("net error", net.netError);
        note("certificate flags", (int)mbedtls_ssl_get_verify_result(&net.ssl));
        note("heap failures", heapFailed);
        return -1;
    }
    noteText("cipher", mbedtls_ssl_get_ciphersuite(&net.ssl));
    return 0;
}

static int readHost(void *context, void *data, int size) {
    (void)context;
    const unsigned began = ticks();
    const int result = mbedtls_ssl_read(&net.ssl, data, size);
    net.netMs += ticks() - began;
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

static int store(void *context, const void *data, int size) {
    (void)context;
    if (!running || (net.stopAt && net.stored >= net.stopAt))
        return -1;
    const unsigned began = ticks();
    const int written = sceIoWrite(net.file, data, size);
    const unsigned spent = ticks() - began;
    net.diskMs += spent;
    if (spent > net.slowest)
        net.slowest = spent;
    if (written != size) {
        note("disk", written);
        return -1;
    }
    mbedtls_sha256_update(&net.sha, data, size);
    net.stored += size;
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
    note("net state", state);
    if (state == notInit) {
        // Память остается занятой до выключения: сетью могла начать пользоваться сама оболочка.
        static char memory[netSize];
        SceNetInitParam param = {memory, sizeof memory, 0};
        const int result = sceNetInit(&param);
        note("net init", result);
        return result;
    }
    return 0;
}

static int prepareTls(void) {
    mbedtls_ssl_config_init(&net.config);
    mbedtls_x509_crt_init(&net.roots);
    int result = 0;
    for (unsigned i = 0; i < sizeof roots / sizeof *roots && !result; i++)
        result = mbedtls_x509_crt_parse_der_nocopy(&net.roots, roots[i].data, roots[i].size);
    if (!result)
        result = mbedtls_ssl_config_defaults(&net.config, MBEDTLS_SSL_IS_CLIENT,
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

static void download(int round) {
    static const FetchIo io = {NULL, openHost, readHost, writeHost, closeHost, store};
    note("round", round);
    net.stored = 0;
    net.netMs = net.diskMs = net.slowest = 0;
    net.file = sceIoOpen(TARGET, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (net.file < 0) {
        note("open file", net.file);
        return;
    }
    mbedtls_sha256_init(&net.sha);
    mbedtls_sha256_starts(&net.sha, 0);
    const unsigned began = ticks();
    net.stopAt = round ? 0 : cutAt;
    int result = fetchFile(&fetch, &io, URL, 0);
    if (!round && result == fetchStopped && running) {
        note("cut at", (int)net.stored);
        net.stopAt = 0;
        result = fetchFile(&fetch, &io, URL, net.stored);
        note("resumed status", fetch.status);
    }
    const unsigned spent = ticks() - began;
    sceIoClose(net.file);
    unsigned char sum[32];
    char text[65];
    mbedtls_sha256_finish(&net.sha, sum);
    mbedtls_sha256_free(&net.sha);
    for (int i = 0; i < 32; i++)
        sceClibSnprintf(text + i * 2, 3, "%02x", sum[i]);
    note("result", result);
    note("http status", fetch.status);
    note("bytes", (int)net.stored);
    noteText("sha256", text);
    note("total ms", spent);
    note("KB/s", spent ? (int)(net.stored * 1000 / 1024 / spent) : 0);
    note("net ms", net.netMs);
    note("disk ms", net.diskMs);
    note("slowest write ms", net.slowest);
    note("game running", playing());
}

static void probe(void) {
    note("priority", sceKernelChangeThreadPriority(sceKernelGetThreadId(), priority));
    noteMemory("free KB before");
    void *memory = NULL;
    const SceUID block = sceKernelAllocMemBlock("horizon_download",
                                                SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, heapSize, NULL);
    if (block < 0 || sceKernelGetMemBlockBase(block, &memory) < 0) {
        note("heap", block);
        return;
    }
    heapSpace = sceClibMspaceCreate(memory, heapSize);
    noteMemory("free KB with heap");
    net.socket = -1;
    int result = prepareNet();
    if (result >= 0) {
        result = prepareTls();
        note("tls ready", result);
        for (int round = 0; !result && round < rounds && running; round++) {
            download(round);
            note("heap peak", heapPeak);
            note("stack free", sceKernelGetThreadStackFreeSize(sceKernelGetThreadId()));
            if (fetch.status != 200 && fetch.status != 206)
                break;
        }
        mbedtls_x509_crt_free(&net.roots);
        mbedtls_ssl_config_free(&net.config);
    }
    note("heap left", heapUsed);
    if (heapSpace)
        sceClibMspaceDestroy(heapSpace);
    heapSpace = NULL;
    sceKernelFreeMemBlock(block);
    sceIoRemove(TARGET);
    noteMemory("free KB after");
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
    unsigned since = 0;
    while (running) {
        const unsigned now = ticks();
        if (!playing()) {
            since = 0;
        } else if (!since) {
            since = now ? now : 1;
            note("game seen", 0);
        } else if (now - since >= playBefore) {
            writeText(STARTING, "1", SCE_O_TRUNC);
            if (!exists(STARTING))
                return 0;
            probe();
            note("finished", 0);
            sceIoRemove(STARTING);
            return 0;
        }
        sceKernelDelayThread(1000 * 1000);
    }
    return 0;
}

void _start() __attribute__((weak, alias("module_start")));
int module_start(SceSize size, const void *data) {
    (void)size;
    (void)data;
    if (skipHeld() || !exists(ASK))
        return SCE_KERNEL_START_NO_RESIDENT;
    if (exists(STARTING)) {
        writeText(LOG, "stopped: the last attempt did not finish\n", SCE_O_APPEND);
        return SCE_KERNEL_START_NO_RESIDENT;
    }
    writeText(LOG, "Horizon Download probe 1\n", SCE_O_TRUNC);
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
