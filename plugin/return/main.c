// Horizon Return: открывает Horizon после закрытия игры, запущенной из него, и ведет меню
// поверх такой игры. Работает в системной оболочке, поэтому не ставит перехватов, а только
// опрашивает список запущенных приложений. SELECT при включении приставки отключает плагин до перезагрузки.
#include <psp2/appmgr.h>
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/netctl.h>
#include <psp2/power.h>
#include <psp2/registrymgr.h>
#include <psp2/rtc.h>
#include <psp2/shellutil.h>
#include <psp2/vshbridge.h>
#include <taihen.h>

#include "../cover/clock.h"
#include "../cover/cover.h"
#include "../cover/menu.h"
#include "logic.h"
#include "load.h"
#include "radio.h"
#include "../download/status.h"

#define FOLDER "ux0:data/Horizon"
#define MARK FOLDER "/return.txt"           // Title ID игры, пишет Horizon.
#define MENU FOLDER "/menu.bin"             // Картинки меню, пишет Horizon.
#define BOOT FOLDER "/start_at_boot"        // Файл создает Horizon: запуск вместе с приставкой.
#define TRYING FOLDER "/start_at_boot.trying" // Есть, пока система открывает Horizon при включении.
#define FAILED FOLDER "/start_at_boot.failed" // Прошлая попытка оборвалась. Horizon выключит настройку.
#define OFF FOLDER "/return.off"            // Файл отключает плагин.
#define STARTING FOLDER "/return.starting"  // Есть, пока запуск не признан удачным.
#define CLOCK FOLDER "/game_clock"          // Частота, выбранная в меню поверх игры. Читает Horizon.
#define RADIO FOLDER "/radio.saved"         // Что было включено до игры. Есть, пока сеть отключена нами.
#define QUEUE FOLDER "/download.list"       // Очередь Horizon Download, он удаляет ее в конце.
#define LOGGING FOLDER "/log.enable"        // Пустой файл включает журналы.
#define LOG FOLDER "/return.log"
#define OLDLOG FOLDER "/return_prev.log"   // Журнал прошлого включения.
#define HORIZON "VLCH00001"

enum { skipButton = SCE_CTRL_SELECT, skipWindow = 5000, stableAfter = 30000, coverLimit = 10000,
       quietAfter = 5000, hiddenLimit = 60000, homeSilentLimit = 3000, radioPause = 1000, radioStart = 10000 };

static volatile int running = 1;
static int logging;
static SceUID worker = -1;

static unsigned ticks(void) {
    return (unsigned)(sceKernelGetProcessTimeWide() / 1000);
}

static int exists(const char *path) {
    SceIoStat stat;
    return sceIoGetstat(path, &stat) >= 0;
}

static void writeFile(const char *path, const char *text, int flags) {
    SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | flags, 0666);
    if (fd < 0)
        return;
    sceIoWrite(fd, text, sceClibStrnlen(text, 256));
    sceIoSyncByFd(fd, 0);
    sceIoClose(fd);
}

// Вокруг сна карта памяти может быть уже или еще недоступна, и запись на нее способна подвесить
// оболочку. Поэтому строки журнала тогда копим в памяти.
static struct {
    int on, used;
    unsigned at;
    char lines[16][128];
} quiet;

static void noteLine(const char *line) {
    if (!quiet.on)
        writeFile(LOG, line, SCE_O_APPEND);
    else if (quiet.used < 16)
        sceClibMemcpy(quiet.lines[quiet.used++], line, 128);
}

static void note(const char *text, int value) {
    if (!logging)
        return;
    char line[128];
    sceClibSnprintf(line, sizeof line, "%u %s 0x%08X\n", ticks(), text, value);
    noteLine(line);
}

// asleep: приставка засыпает или только что проснулась.
static void quietStep(int asleep, unsigned now) {
    if (asleep) {
        quiet.on = 1;
        quiet.at = now;
    } else if (quiet.on && now - quiet.at >= quietAfter) {
        quiet.on = 0;
        for (int i = 0; i < quiet.used; i++)
            writeFile(LOG, quiet.lines[i], SCE_O_APPEND);
        quiet.used = 0;
    }
}

static int skipHeld(void) {
    SceCtrlData pad;
    sceClibMemset(&pad, 0, sizeof pad);
    return sceCtrlPeekBufferPositive(0, &pad, 1) > 0 && (pad.buttons & skipButton);
}

static int readMark(char *game, int *clock, int *wireless) {
    SceUID fd = sceIoOpen(MARK, SCE_O_RDONLY, 0);
    if (fd < 0)
        return 0;
    int size = sceIoRead(fd, game, 13);
    sceIoClose(fd);
    sceIoRemove(MARK);
    // После Title ID через пробел идут частота и сеть в игре, прежний Horizon их не пишет.
    *wireless = size == 13 && game[11] == ' ' && game[12] > '0' && game[12] < '0' + gameRadioModes
                    ? game[12] - '0' : gameRadioOn;
    *clock = size >= 11 && game[9] == ' ' && game[10] > '0' && game[10] < '0' + gameClockModes
                 ? game[10] - '0' : gameClockOff;
    game[9] = 0;
    if (size < 9)
        return 0;
    for (int i = 0; i < 9; i++)
        if (!((game[i] >= 'A' && game[i] <= 'Z') || (game[i] >= '0' && game[i] <= '9')))
            return 0;
    return sceClibStrncmp(game, HORIZON, 9) != 0;
}

// Возвращает 0, если система не отдала список: тогда решений не принимаем.
// Игру, которую уже видели, помним по номерам: вокруг сна система может не назвать имя или процесс,
// хотя игра жива. Точно знает модуль ядра; без него закрытой считаем ту, которой нет ни в списке,
// ни среди процессов.
static struct {
    SceUID pid;
    int app, kernel; // kernel: модуль ядра умеет отвечать и следит за этой игрой.
    int kept; // Система игру не показала, но она жива.
    unsigned listedAt; // Когда система показывала ее в последний раз.
    int listed, count, error; // Что ответила система в последний раз, для журнала.
} seen;

static int look(const char *game, ReturnInput *in, SceUID *gamePid, int *gameApp,
                SceUID *horizonPid) {
    char name[64];
    SceInt32 ids[16];
    sceClibMemset(in, 0, sizeof *in);
    *gamePid = *horizonPid = 0;
    int count = sceAppMgrGetRunningAppIdListForShell(ids, 16);
    if (count < 0)
        return 0;
    if (count > 16)
        count = 16;
    seen.count = count;
    seen.kept = seen.listed = seen.error = 0;
    for (int i = 0; i < count; i++) {
        SceUID pid = sceAppMgrGetProcessIdByAppIdForShell(ids[i]);
        sceClibMemset(name, 0, sizeof name);
        const int named = pid > 0 ? sceAppMgrGetNameById(pid, name) : pid;
        if (pid <= 0 || named < 0) {
            if (seen.pid && ids[i] == seen.app) {
                seen.listed = 1;
                seen.error = named;
            }
            continue;
        }
        if (!sceClibStrncmp(name, "NPXS10079", 10))
            in->ready = 1;
        if (!sceClibStrncmp(name, HORIZON, 10)) {
            in->horizon = 1;
            *horizonPid = pid;
        } else if (game[0] && !sceClibStrncmp(name, game, 10)) {
            in->game = 1;
            *gamePid = pid;
            *gameApp = ids[i];
        } else if (sceClibStrncmp(name, "NPXS", 4))
            in->other = 1;
    }
    if (in->game) {
        seen.pid = *gamePid;
        seen.app = *gameApp;
        seen.listedAt = ticks();
    } else if (seen.pid && game[0]) {
        sceClibMemset(name, 0, sizeof name);
        // Во время сна лишний раз систему не спрашиваем. Если игры не видно слишком долго, ядро
        // могло пропустить ее закрытие: тогда проверяем процесс.
        const int alive = seen.kernel && ticks() - seen.listedAt < hiddenLimit ? horizonGameAlive() : -1;
        if (alive > 0 || (alive < 0 && (seen.listed ||
            (sceAppMgrGetNameById(seen.pid, name) >= 0 && !sceClibStrncmp(name, game, 10))))) {
            in->game = 1;
            *gamePid = seen.pid;
            *gameApp = seen.app;
            seen.kept = 1;
        }
    }
    return 1;
}

// Спала ли приставка с прошлого вызова: часы ушли вперед больше, чем на несколько пауз опроса.
static int slept(void) {
    static SceUInt64 last;
    SceRtcTick tick;
    if (sceRtcGetCurrentTick(&tick) < 0)
        return 0;
    const SceUInt64 before = last;
    last = tick.tick;
    return before && last > before && last - before > 3000000;
}

// Модуль ядра необязателен: без него возврат работает, но LiveArea видна.
static int coverLoaded(void) {
    int buffer[2] = {0, 0};
    return _vshKernelSearchModuleByName("HorizonCover", buffer) >= 0;
}

// Меню поверх игры. Пока оно доступно, короткое нажатие PS не открывает LiveArea.
static struct {
    int ready, locked, flags;
    unsigned startedAt, statusAt;
    int clock; // Режим частоты из clock.h.
    int (*lock)(SceShellUtilLockType), (*unlock)(SceShellUtilLockType);
    int (*netState)(int *), (*netInfo)(int, SceNetCtlInfo *);
    void (*download)(DownloadStatus *);
} menu;

static void menuUnlock(void) {
    if (!menu.locked)
        return;
    horizonMenuPoll(0);
    const int result = menu.unlock(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN_2);
    if (result < 0)
        note("PS unlock", result);
    menu.locked = 0;
}

// Внутри Horizon короткое нажатие PS открывает его главную страницу. Кнопка занята, только пока
// Horizon отвечает: если он завис или свернут, PS работает как обычно.
static unsigned homeSilentAt; // 0: Horizon отвечает.
static void homeStep(SceUID pid, int game, unsigned now) {
    static int locked;
    static SceUID refused;
    if (!menu.lock || !menu.unlock || (pid && pid == refused))
        return;
    if (!pid && !locked)
        return;
    const int alive = horizonHomeListen(pid, locked) == 1;
    if (alive || !locked || game) {
        homeSilentAt = 0;
    } else {
        // Horizon замолкает и тогда, когда приставка засыпает: в этот миг на карту не пишем и
        // оболочку не трогаем. Кнопку возвращаем, только если он молчит дольше.
        quietStep(1, now);
        if (!homeSilentAt)
            homeSilentAt = now ? now : 1;
        if (now - homeSilentAt < homeSilentLimit)
            return;
        homeSilentAt = 0;
    }
    if (alive && !locked) {
        const int result = menu.lock(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN_2);
        note("home PS lock", result);
        if (result < 0) {
            refused = pid;
            return;
        }
        locked = 1;
        horizonHomeListen(pid, 1);
    } else if (!alive && locked) {
        note("home PS unlock", menu.unlock(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN_2));
        locked = 0;
    }
}

static DownloadStatus downloadNow(void) {
    // Плагин загрузки необязателен и мог запуститься позже этого.
    DownloadStatus download = {-1, -1, -1};
    if (!menu.download)
        taiGetModuleExportFunc("HorizonDownload", TAI_ANY_LIBRARY, DOWNLOAD_STATUS_NID,
                               (uintptr_t *)&menu.download);
    if (menu.download)
        menu.download(&download);
    return download;
}

// Wi-Fi и Bluetooth: 0 выключает, 1 включает. В ответе чтения биты 0 и 3 значат «включено».
int sceWlanGetConfiguration(void);
int sceWlanSetConfiguration(int on);
int sceBtGetConfiguration(void);
int sceBtSetConfiguration(int on);
int sceBtGetRegisteredInfo(int device, int unknown, void *info, SceSize size);
int sceBtGetConnectingInfo(unsigned mac0, unsigned mac1);

// Сеть на время игры. Прежнее состояние храним в файле: если приставка выключится посреди игры,
// вернем его при следующем включении.
static struct {
    RadioLogic logic;
    int mode, wifi, bluetooth, plane; // Режим игры и то, что было до нее.
    int cutMode, woke;
    unsigned at;
} radio;

static int radioOn(int configuration) {
    return configuration >= 0 && (configuration & 9) != 0;
}

// Подключены ли наушники или геймпад. Если узнать не удалось, считаем, что да.
static int bluetoothBusy(void) {
    static unsigned char devices[8][0x100];
    sceClibMemset(devices, 0, sizeof devices);
    const int count = sceBtGetRegisteredInfo(0, 0, devices, 8);
    note("bluetooth devices", count);
    if (count < 0)
        return 1;
    for (int i = 0; i < count && i < 8; i++) {
        const unsigned char *mac = devices[i];
        const int state = sceBtGetConnectingInfo(
            (unsigned)mac[3] << 24 | mac[2] << 16 | mac[1] << 8 | mac[0], mac[5] << 8 | mac[4]);
        note("bluetooth state", state);
        if (state != 1) // 1 - связи нет.
            return 1;
    }
    return 0;
}

static void radioCutNow(void) {
    int plane = 0;
    sceRegMgrGetKeyInt("/CONFIG/SYSTEM", "flight_mode", &plane);
    const int wifi = sceWlanGetConfiguration(), bluetooth = sceBtGetConfiguration();
    note("wifi before", wifi);
    note("bluetooth before", bluetooth);
    note("plane before", plane);
    radio.wifi = radioOn(wifi);
    radio.bluetooth = 0;
    radio.plane = plane != 0;
    radio.cutMode = radio.mode;
    // Авиарежим уже включил сам пользователь, и Wi-Fi внутри него тоже его выбор.
    if (radio.plane && radio.mode == gameRadioPlane) {
        radio.cutMode = gameRadioOn;
        return;
    }
    // У PS TV геймпад работает только через Bluetooth.
    if (radio.mode == gameRadioPlane && radioOn(bluetooth) && !vshSblAimgrIsDolce())
        radio.bluetooth = !bluetoothBusy();
    const char saved[5] = {(char)('0' + radio.cutMode), (char)('0' + radio.wifi),
                           (char)('0' + radio.bluetooth), (char)('0' + radio.plane), 0};
    writeFile(RADIO, saved, SCE_O_TRUNC);
    if (radio.mode == gameRadioPlane)
        note("plane on", sceRegMgrSetKeyInt("/CONFIG/SYSTEM", "flight_mode", 1));
    if (radio.wifi)
        note("wifi off", sceWlanSetConfiguration(0));
    if (radio.bluetooth)
        note("bluetooth off", sceBtSetConfiguration(0));
    note("wifi after", sceWlanGetConfiguration());
    note("bluetooth after", sceBtGetConfiguration());
}

static void radioRestoreNow(void) {
    if (radio.cutMode == gameRadioOn)
        return;
    int wanted = 1;
    if (radio.cutMode == gameRadioPlane && !radio.plane)
        note("plane off", sceRegMgrSetKeyInt("/CONFIG/SYSTEM", "flight_mode", 0));
    // Wi-Fi могли выключить в настройках уже во время игры.
    if (sceRegMgrGetKeyInt("/CONFIG/NET", "wifi_flag", &wanted) < 0)
        wanted = 1;
    if (radio.wifi && wanted && !radioOn(sceWlanGetConfiguration()))
        note("wifi on", sceWlanSetConfiguration(1));
    if (radio.bluetooth && !radioOn(sceBtGetConfiguration()))
        note("bluetooth on", sceBtSetConfiguration(1));
    note("wifi now", sceWlanGetConfiguration());
    radio.cutMode = gameRadioOn;
    sceIoRemove(RADIO);
}

// Приставка выключилась посреди игры: вернем сеть, как только оболочка загрузится.
static void radioLoad(void) {
    char saved[4];
    const SceUID fd = sceIoOpen(RADIO, SCE_O_RDONLY, 0);
    if (fd < 0)
        return;
    const int size = sceIoRead(fd, saved, sizeof saved);
    sceIoClose(fd);
    if (size == 4 && saved[0] > '0' && saved[0] < '0' + gameRadioModes) {
        radio.cutMode = saved[0] - '0';
        radio.wifi = saved[1] == '1';
        radio.bluetooth = saved[2] == '1';
        radio.plane = saved[3] == '1';
        radio.logic.cut = 1;
        note("radio was left off", radio.cutMode);
    } else {
        sceIoRemove(RADIO);
    }
}

// Вокруг сна не вызывается: карта и сеть могут быть не готовы.
static void radioUpdate(ReturnState state, unsigned now) {
    if (now - radio.at < radioPause)
        return;
    radio.at = now;
    RadioInput in = {state == returnPlaying                              ? 1
                     : state == returnIdle || state == returnOpened ? 0
                                                                    : -1,
                     radio.mode, 0, radio.woke};
    radio.woke = 0;
    if (in.playing > 0 && in.mode != gameRadioOn) {
        in.queue = downloadNow().load >= 0 || (menu.download && exists(QUEUE));
    }
    const RadioAction action = radioStep(&radio.logic, &in);
    if (action == radioCut) {
        radioCutNow();
    } else if (action == radioRestore) {
        radioRestoreNow();
    } else if (action == radioCheck && radio.cutMode != gameRadioOn) {
        if (radio.wifi && radioOn(sceWlanGetConfiguration()))
            note("wifi off after sleep", sceWlanSetConfiguration(0));
        if (radio.bluetooth && radioOn(sceBtGetConfiguration()))
            note("bluetooth off after sleep", sceBtSetConfiguration(0));
    }
}

static CoreLoad cores;

// Раз в секунду, пока игра на экране. В журнал раз в десять секунд: FPS, частота и ядра рядом.
static void loadStep(unsigned now, int playing) {
    static unsigned writtenAt;
    if (!playing) {
        loadPause(&cores);
        writtenAt = now;
        return;
    }
    const int64_t time = sceKernelGetSystemTimeWide();
    if (!loadDue(&cores, time))
        return;
    SceKernelSystemInfo info;
    sceClibMemset(&info, 0, sizeof info);
    info.size = sizeof info;
    const int result = sceKernelGetSystemInfo(&info);
    static int reported;
    if (!reported) {
        reported = 1;
        note("core load", result);
    }
    if (result < 0)
        return;
    uint64_t idle[loadCores];
    for (int i = 0; i < loadCores; i++)
        sceClibMemcpy(&idle[i], &info.cpuInfo[i].idleClock, sizeof idle[i]);
    const int measured = cores.at != 0;
    loadSample(&cores, time, idle);
    if (measured && cores.count && horizonLinked((const void *)horizonCoreLoad))
        horizonCoreLoad(loadBusy(&cores), loadPeak(&cores));
    if (!logging || !cores.count || now - writtenAt < 10000 ||
        !horizonLinked((const void *)horizonClockInfo))
        return;
    writtenAt = now;
    char line[128];
    sceClibSnprintf(line, sizeof line,
                    "%u play mode %d fps %d mhz %d step %d spare %d goal %d gpu %d held %d useless %d %d cores %d %d %d %d\n", now,
                    horizonClockInfo(horizonInfoMode), horizonClockInfo(horizonInfoFps),
                    horizonClockInfo(horizonInfoMhz), horizonClockInfo(horizonInfoLevel),
                    horizonClockInfo(horizonInfoSpare), horizonClockInfo(horizonInfoGoal),
                    horizonClockInfo(horizonInfoGpu), horizonClockInfo(horizonInfoHeld),
                    horizonClockInfo(horizonInfoUselessCpu),
                    horizonClockInfo(horizonInfoUselessGpu),
                    loadAverage(&cores, 0), loadAverage(&cores, 1), loadAverage(&cores, 2),
                    loadAverage(&cores, 3));
    noteLine(line);
}

static void menuSendStatus(unsigned now) {
    MenuStatus status;
    SceDateTime clock;
    sceClibMemset(&status, 0, sizeof status);
    sceClibMemset(&clock, 0, sizeof clock);
    if (sceRtcGetCurrentClockLocalTime(&clock) >= 0) {
        status.hour = clock.hour;
        status.minute = clock.minute;
    }
    status.battery = scePowerGetBatteryLifePercent();
    status.played = (now - menu.startedAt) / 60000;
    int plane = 0, state = 0;
    if (sceRegMgrGetKeyInt("/CONFIG/SYSTEM", "flight_mode", &plane) >= 0)
        status.plane = plane != 0;
    if (menu.netState && menu.netInfo && menu.netState(&state) >= 0 &&
        state == SCE_NETCTL_STATE_CONNECTED) {
        SceNetCtlInfo info;
        sceClibMemset(&info, 0, sizeof info);
        if (menu.netInfo(SCE_NETCTL_INFO_GET_RSSI_PERCENTAGE, &info) >= 0 &&
            info.rssi_percentage <= 100)
            status.wifi = info.rssi_percentage ? (info.rssi_percentage + 24) / 25 : 1;
    }
    const DownloadStatus download = downloadNow();
    status.load = download.load;
    status.percent = download.percent;
    status.left = download.left;
    status.coresKnown = cores.count > 0;
    for (int i = 0; i < loadCores; i++)
        status.cores[i] = loadAverage(&cores, i);
    horizonMenuStatus(&status);
    menu.statusAt = now;
}

// Передает картинки ядру. Без файла, для чужой игры или при отказе меню просто не будет.
static int menuLoad(const char *game) {
    void *memory = NULL;
    int result = -1;
    if (!menu.lock || !menu.unlock)
        return -1;
    SceUID fd = sceIoOpen(MENU, SCE_O_RDONLY, 0);
    if (fd < 0)
        return fd;
    SceUID block = sceKernelAllocMemBlock("horizon_menu", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
                                          menuArtLimit, NULL);
    if (block >= 0 && sceKernelGetMemBlockBase(block, &memory) >= 0) {
        int size = 0, part;
        while (size < menuArtLimit &&
               (part = sceIoRead(fd, (char *)memory + size, menuArtLimit - size)) > 0)
            size += part;
        const MenuArt *art = memory;
        if (menuArtValid(art, size) && !sceClibStrncmp(art->game, game, 10))
            result = horizonMenuLoad(memory, size);
    } else if (block < 0) {
        result = block;
    }
    if (block >= 0)
        sceKernelFreeMemBlock(block);
    sceIoClose(fd);
    return result;
}

static void menuPrepare(void) {
    int (*init)(int) = NULL;
    taiGetModuleExportFunc("SceShellSvc", 0xD2B1C8AE, 0xE8AD11EC, (uintptr_t *)&init);
    taiGetModuleExportFunc("SceShellSvc", 0xD2B1C8AE, 0xA9537233, (uintptr_t *)&menu.lock);
    taiGetModuleExportFunc("SceShellSvc", 0xD2B1C8AE, 0x21A6CF54, (uintptr_t *)&menu.unlock);
    taiGetModuleExportFunc("SceLibNetCtl", 0xC6083AE1, 0x6D26AC68, (uintptr_t *)&menu.netState);
    taiGetModuleExportFunc("SceLibNetCtl", 0xC6083AE1, 0xB26D07F3, (uintptr_t *)&menu.netInfo);
    if (init)
        init(0); // Повторный вызов возвращает ошибку, это нормально.
    note("PS lock found", menu.lock && menu.unlock);
}

static void menuStep(unsigned now, int app) {
    if (now - menu.statusAt >= 2000)
        menuSendStatus(now);
    const int before = menu.flags;
    menu.flags = horizonMenuPoll(menu.locked);
    if ((menu.flags ^ before) & horizonMenuOpen)
        note("menu open", (menu.flags & horizonMenuOpen) != 0);
    if ((menu.flags & ~before) & horizonMenuOpen && horizonLinked((const void *)horizonClockInfo)) {
        note("fps x100", horizonClockInfo(horizonInfoFps));
        note("mhz", horizonClockInfo(horizonInfoMhz));
        note("frames", horizonClockInfo(horizonInfoFrames));
        note("frames held", horizonClockInfo(horizonInfoHeld));
        note("frames repeated", horizonClockInfo(horizonInfoRepeated));
        note("spare", horizonClockInfo(horizonInfoSpare));
        note("goal x10", horizonClockInfo(horizonInfoGoal));
        note("screen wait", horizonClockInfo(horizonInfoScreen));
    }
    if ((before & ~menu.flags) & horizonMenuOpen && horizonLinked((const void *)horizonClockInfo)) {
        const int mode = horizonClockInfo(horizonInfoMode);
        if (mode >= 0 && mode != menu.clock) {
            const char text[2] = {(char)('0' + mode), 0};
            menu.clock = mode;
            note("clock chosen", mode);
            writeFile(CLOCK, text, SCE_O_TRUNC);
        }
    }
    if (menu.flags & horizonMenuFailed) {
        // Для этой игры PS снова открывает LiveArea.
        note("menu failed", horizonMenuError());
        menuUnlock();
        menu.ready = 0;
        return;
    }
    if (menu.flags & horizonMenuClose)
        note("close game", sceAppMgrDestroyAppByAppId(app));
    const int wanted = menu.flags & (horizonMenuFront | horizonMenuOpen);
    if (wanted && !menu.locked) {
        const int result = menu.lock(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN_2);
        note("PS lock", result);
        if (result >= 0)
            menu.locked = 1;
        else
            menu.ready = 0;
    } else if (!wanted) {
        menuUnlock();
    }
}

static int work(SceSize size, void *data) {
    (void)size;
    (void)data;
    const unsigned started = ticks();
    // Пока приставка загружается, кнопку ловим здесь: в module_start она может еще не читаться.
    while (running && ticks() - started < skipWindow) {
        if (skipHeld()) {
            sceIoRemove(STARTING);
            note("skipped by button", 0);
            return 0;
        }
        sceKernelDelayThread(50 * 1000);
    }
    sceIoRemove(MARK); // Метка прошлого включения.

    char game[16];
    sceClibMemset(game, 0, sizeof game);
    ReturnLogic logic;
    sceClibMemset(&logic, 0, sizeof logic);
    int stable = 0;
    BootLogic boot = {0, !exists(BOOT) || exists(FAILED), 0, 0, 0};
    int bootCover = 0;
    const int cover = coverLoaded();
    note("cover module", cover);
    const int home = cover && horizonLinked((const void *)horizonHomeListen);
    note("home module", home);
    if (cover)
        menuPrepare();
    radioLoad();
    SceUID armed = 0;
    int woke = 0;
    while (running) {
        const unsigned now = ticks();
        if (slept()) {
            woke = 1; // До первого ответа системы.
            radio.woke = 1;
            homeSilentAt = 0;
            quietStep(1, now);
            note("woke up, state", logic.state);
        }
        if (!stable && now - started >= stableAfter) {
            stable = 1;
            sceIoRemove(STARTING);
        }
        ReturnInput in;
        SceUID gamePid, horizonPid;
        int gameApp = 0;
        if (look(game, &in, &gamePid, &gameApp, &horizonPid)) {
            // Живую игру система прячет, когда засыпает.
            quietStep(in.game && seen.kept, now);
            if (home)
                homeStep(in.game ? 0 : horizonPid, in.game, now); // Замок PS общий, меню игры важнее.
            if (!boot.done) {
                in.cancel = skipHeld();
                if (bootStep(&boot, &in, now, now - started)) {
                    if (boot.asks == 1) {
                        note("shell is ready", now - started);
                        writeFile(TRYING, "1", SCE_O_TRUNC);
                        if (cover && horizonLinked((const void *)horizonBootCover)) {
                            bootCover = horizonBootCover(coverLimit) >= 0;
                            note("boot cover", bootCover);
                        }
                    }
                    const int result = sceAppMgrLaunchAppByUri(0xFFFFF, "psgm:play?titleid=" HORIZON);
                    if (result >= 0)
                        bootAccepted(&boot, now);
                    if (result >= 0 || boot.asks == 1)
                        note("start at boot", result);
                } else if (boot.done) {
                    note("start at boot done", boot.ready | in.horizon << 1);
                    sceIoRemove(TRYING);
                    if (bootCover && !in.horizon)
                        horizonCoverOff();
                }
            }
            const int closing = logic.state >= returnPlaying && !in.game;
            in.cancel = closing && skipHeld();
            if (closing && in.horizon)
                note("Horizon is back", logic.asks);
            in.woke = woke;
            woke = 0;
            const ReturnState before = logic.state;
            const ReturnAction action = returnStep(&logic, &in, now);
            if (before == returnPlaying && logic.state != returnPlaying) {
                note("game is gone, apps", seen.count);
                if (menu.clock && horizonLinked((const void *)horizonClockInfo)) {
                    static const char *const names[gameClockLevels] = {
                        "clock 111 windows", "clock 222 windows", "clock 333 windows",
                        "clock 444 windows", "clock 500 windows"};
                    for (int i = 0; i < gameClockLevels; i++)
                        note(names[i], horizonClockInfo(horizonInfoLevels + i));
                    note("clock gpu windows", horizonClockInfo(horizonInfoGpuWindows));
                    note("clock low windows", horizonClockInfo(horizonInfoLows));
                    note("clock changes", horizonClockInfo(horizonInfoChanges));
                }
            } else if (before > returnPlaying && logic.state == returnPlaying)
                note("game is still here", gamePid);
            static int hiddenGame;
            if (in.game && seen.kept != hiddenGame)
                note(seen.kept ? "game hidden by system" : "game listed again", seen.error);
            hiddenGame = in.game && seen.kept;
            if (cover && logic.state == returnPlaying && gamePid && gamePid != armed) {
                const int watched = horizonCoverArm(gamePid, coverLimit);
                note("cover", watched);
                seen.kernel = watched >= 0 && horizonLinked((const void *)horizonGameAlive);
                note("exit watch", seen.kernel ? horizonGameAlive() : -2);
                if (watched >= 0 && menu.clock && horizonLinked((const void *)horizonClockMode)) {
                    note("game clock", menu.clock);
                    note("clock limit", horizonClockMode(menu.clock));
                }
                // Перезапуск той же игры время не обнуляет.
                if (!armed)
                    menu.startedAt = now;
                armed = gamePid;
                sceClibMemset(&cores, 0, sizeof cores);
                menuUnlock();
                menuSendStatus(now);
                const int loaded = menuLoad(game);
                note("menu art", loaded);
                menu.ready = loaded >= 0;
            }
            if (menu.ready && gamePid && gamePid == armed && !seen.kept) {
                menuStep(now, gameApp);
                loadStep(now, (menu.flags & (horizonMenuFront | horizonMenuOpen)) == horizonMenuFront);
            } else {
                menuUnlock();
                menu.flags = 0;
                loadStep(now, 0);
            }
            if (action == returnReadMark) {
                seen.pid = seen.kernel = 0;
                if (readMark(game, &menu.clock, &radio.mode))
                    returnBegin(&logic, now);
                else
                    game[0] = 0;
            } else if (action == returnOpen) {
                const int result = sceAppMgrLaunchAppByUri(0x20000, "psgm:play?titleid=" HORIZON);
                if (logic.tries == 1 || result >= 0)
                    note("open Horizon", result);
                // Черный экран уберет первый кадр Horizon.
                if (result >= 0)
                    returnAccepted(&logic, now);
            }
            // Сеть возвращаем уже после запроса на открытие Horizon, чтобы его не задерживать.
            if (!quiet.on && now - started >= radioStart)
                radioUpdate(logic.state, now);
            // Возврата не будет: отмена, другое приложение или отказ системы.
            if (armed && logic.state == returnIdle) {
                if (!in.horizon)
                    horizonCoverOff();
                armed = 0;
            }
        }
        sceKernelDelayThread(menu.flags & horizonMenuOpen   ? 40 * 1000
                             : logic.state >= returnPlaying || !boot.done ? 100 * 1000
                                                            : 500 * 1000);
    }
    menuUnlock();
    if (radio.logic.cut)
        radioRestoreNow();
    if (home)
        homeStep(0, 1, 0);
    if (armed)
        horizonCoverOff();
    // Штатная выгрузка не считается неудачным запуском.
    sceIoRemove(STARTING);
    return 0;
}

void _start() __attribute__((weak, alias("module_start")));
int module_start(SceSize size, const void *data) {
    (void)size;
    (void)data;
    logging = exists(LOGGING);
    if (skipHeld() || exists(OFF)) {
        sceIoRemove(STARTING);
        return SCE_KERNEL_START_NO_RESIDENT;
    }
    // Система зависла, открывая Horizon: больше не пробуем, пока настройку не включат снова.
    if (exists(TRYING)) {
        sceIoRemove(FAILED);
        sceIoRename(TRYING, FAILED);
    }
    // Прошлый запуск оборвался раньше 30 секунд: одно включение пропускаем.
    if (exists(STARTING)) {
        sceIoRemove(STARTING);
        if (logging)
            writeFile(LOG, "skipped after an unfinished start\n", SCE_O_APPEND);
        return SCE_KERNEL_START_NO_RESIDENT;
    }
    sceIoMkdir(FOLDER, 0777);
    sceIoRemove(OLDLOG);
    if (logging) {
        sceIoRename(LOG, OLDLOG);
        writeFile(LOG, "Horizon Return 42\n", SCE_O_TRUNC);
    } else {
        sceIoRemove(LOG);
    }
    writeFile(STARTING, "1", SCE_O_TRUNC);
    // Без защитного файла не работаем.
    if (!exists(STARTING))
        return SCE_KERNEL_START_NO_RESIDENT;
    worker = sceKernelCreateThread("horizon_return", work, 0x10000100, 0x4000, 0, 0, NULL);
    if (worker < 0 || sceKernelStartThread(worker, 0, NULL) < 0) {
        if (worker >= 0)
            sceKernelDeleteThread(worker);
        sceIoRemove(STARTING);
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
