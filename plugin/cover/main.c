// Horizon Cover: прячет LiveArea, пока Horizon открывается после игры, и показывает меню поверх игры.
// При загрузке ничего не делает. Перехват экрана ставится по первому запросу Horizon Return,
// который к этому времени уже прошел свои проверки запуска.
#include <psp2kern/ctrl.h>
#include <psp2kern/display.h>
#include <psp2kern/kernel/cpu.h>
#include <psp2kern/kernel/modulemgr.h>
#include <psp2kern/kernel/proc_event.h>
#include <psp2kern/kernel/suspend.h>
#include <psp2kern/kernel/sysclib.h>
#include <psp2kern/kernel/sysmem.h>
#include <psp2kern/kernel/threadmgr.h>
#include <taihen.h>

#include "cover.h"
#include "menu.h"

enum { maxQuietMs = 40000, maxLimitMs = 10000, appSettleUs = 4000000 };

static tai_hook_ref_t frameRef, soundRef;
static SceUID soundHook = -1;
static volatile SceInt64 quietUntil;
static int (*soundConfig)(int port, int type);
static SceUID frameHook = -1, eventHandler = -1;
static volatile SceUID shell, game, gameGuid;
static volatile int hidden, launching; // launching: ждем кадров игры, а не Horizon.
static volatile SceUID launcher;
static volatile SceInt64 limitUs, until, appSince;

// Меню. Память: картинки, запас под пунктами для перерисовки, одна строка кадра.
enum {
    backupSize = (menuPanelW + 2) * (menuPanelH + 2) * 4,
    menuMemory = (menuArtLimit + backupSize + menuWidth * 4 + 0xFFF) & ~0xFFF,
    pollUs = 16000, idleUs = 100000,
    shortPressUs = 500000,   // Дольше: это системное быстрое меню.
    frontUs = 1500000,       // Игра без новых кадров считается свернутой.
    closeLimitUs = 5000000,
    releaseLimitUs = 700000,
    homeAliveUs = 3000000,   // Horizon молчит дольше: он занят или завис, PS отдаем системе.
    suspendStatus = 0x1C
};
// Функции SceProcessmgr: номера отличаются в прошивках до 3.60 и после.
int module_get_export_func(SceUID pid, const char *module, uint32_t library, uint32_t nid,
                           uintptr_t *function);
static int (*suspendProcess)(SceUID pid, int status);
static int (*resumeProcess)(SceUID pid);

static SceUID menuBlock = -1, menuWorker = -1;
static MenuArt *art;
static uint32_t *backup, *line;
static volatile int menuRunning, artReady, listening, menuOpen, closeChosen, menuFailed, menuErrorCode;
static volatile SceUID suspended;
static volatile SceInt64 frameAt, closingUntil;
static volatile SceUID home, homeGuid, homeCaller;
static volatile SceInt64 homeSeenAt;
static volatile int homeListening, homePressed;
static MenuStatus status;
static MenuPlaces places;
static SceDisplayFrameBuf screen;
static int selected;

// Игра не должна остаться приостановленной, кто бы ни закрыл меню.
static void resumeGame(void) {
    const SceUID pid = __atomic_exchange_n(&suspended, 0, __ATOMIC_ACQ_REL);
    if (pid > 0)
        resumeProcess(pid);
}

static int copyRow(int y, int x, int count, int store) {
    uint32_t *address = (uint32_t *)screen.base + (unsigned)y * screen.pitch + x;
    return store ? ksceKernelCopyToUserProc(suspended, address, line, count * 4)
                 : ksceKernelCopyFromUserProc(suspended, line, address, count * 4);
}

static int drawPanel(void) {
    const MenuArea area = menuPanelArea(screen.width, screen.height);
    MenuPlaces panel;
    menuPanel(&panel, art, selected);
    for (int y = 0; y < area.h; y++) {
        memcpy(line, backup + y * area.w, area.w * 4);
        menuBlendRow(art, &panel, screen.width, screen.height, area.y + y, area.x, area.w, line);
        const int result = copyRow(area.y + y, area.x, area.w, 1);
        if (result < 0)
            return result;
    }
    return 0;
}

// Рисует прямо в последний кадр игры: после продолжения она сама выведет новый.
static int drawMenu(void) {
    SceDisplayFrameBufInfo info;
    memset(&info, 0, sizeof info);
    info.size = sizeof info;
    int result = ksceDisplayGetProcFrameBufInternal(suspended, 0, 0, &info);
    if (result < 0)
        return result;
    screen = info.framebuf;
    if (!screen.base)
        return -2;
    if (screen.pixelformat != SCE_DISPLAY_PIXELFORMAT_A8B8G8R8)
        return -0x1000 - (int)(screen.pixelformat >> 24);
    if (screen.width < 320 || screen.height < 180 || screen.width > menuWidth ||
        screen.height > menuHeight || screen.pitch < screen.width || screen.pitch > 4096)
        return -3;
    const MenuArea area = menuPanelArea(screen.width, screen.height);
    if (area.w * area.h * 4 > backupSize)
        return -4;
    menuLayout(&places, art, &status);
    for (int y = 0; y < (int)screen.height; y++) {
        if ((result = copyRow(y, 0, screen.width, 0)) < 0)
            return result;
        menuDim(line, screen.width);
        menuBlendRow(art, &places, screen.width, screen.height, y, 0, screen.width, line);
        if (y >= area.y && y < area.y + area.h)
            memcpy(backup + (y - area.y) * area.w, line + area.x, area.w * 4);
        if ((result = copyRow(y, 0, screen.width, 1)) < 0)
            return result;
    }
    selected = menuResume;
    return drawPanel();
}

static void openMenu(void) {
    const SceUID pid = gameGuid ? gameGuid : game;
    int result = -1;
    if (pid > 0 && (result = suspendProcess(pid, suspendStatus)) >= 0) {
        suspended = pid;
        menuOpen = 1;
        // Ждем, пока на экран выйдет последний готовый кадр.
        ksceKernelDelayThread(40000);
        if ((result = drawMenu()) >= 0)
            return;
        menuOpen = 0;
        resumeGame();
    }
    menuErrorCode = result;
    menuFailed = 1;
    listening = 0;
}

static uint32_t buttonsNow(void) {
    SceCtrlData pad;
    memset(&pad, 0, sizeof pad);
    return ksceCtrlPeekBufferPositive(0, &pad, 1) > 0 ? pad.buttons : 0;
}

static void leaveMenu(int close) {
    // Нажатие в меню не должно попасть в игру.
    const SceInt64 from = ksceKernelGetSystemTimeWide();
    while (menuOpen && !(buttonsNow() & SCE_CTRL_POWER) &&
           (buttonsNow() & (SCE_CTRL_CROSS | SCE_CTRL_CIRCLE | SCE_CTRL_PSBUTTON)) &&
           ksceKernelGetSystemTimeWide() - from < releaseLimitUs)
        ksceKernelDelayThread(pollUs);
    if (close && menuOpen) {
        // Пока игра закрывается, вместо ее кадров черный экран.
        // Слой LiveArea прячем сразу: оболочка может показать его раньше, чем процесс игры завершится.
        closingUntil = ksceKernelGetSystemTimeWide() + closeLimitUs;
        launching = 0;
        appSince = 0;
        until = closingUntil;
        hidden = 1;
        closeChosen = 1;
    }
    menuOpen = 0;
    resumeGame();
}

static int menuWork(SceSize size, void *data) {
    (void)size;
    (void)data;
    uint32_t last = ~0u;
    SceInt64 pressedAt = 0, tickAt = 0;
    while (menuRunning) {
        ksceKernelDelayThread(listening || menuOpen || homeListening ? pollUs : idleUs);
        if (!listening && !menuOpen && !homeListening) {
            last = ~0u;
            pressedAt = 0;
            continue;
        }
        const uint32_t now = buttonsNow(), pressed = now & ~last;
        const SceInt64 time = ksceKernelGetSystemTimeWide();
        const int released = (last & ~now & SCE_CTRL_PSBUTTON) != 0;
        last = now;
        if (!menuOpen) {
            if (pressed & SCE_CTRL_PSBUTTON)
                pressedAt = time;
            if (released && pressedAt) {
                const int brief = time - pressedAt < shortPressUs;
                pressedAt = 0;
                if (brief && homeListening)
                    homePressed = 1;
                else if (brief && listening && artReady && time - frameAt < frontUs)
                    openMenu();
            }
            continue;
        }
        // Приостановленная игра не должна встретить автоматический сон.
        if (time - tickAt > 1000000) {
            tickAt = time;
            ksceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
        }
        if (pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) {
            selected = selected == menuClose ? menuResume : menuClose;
            if (drawPanel() < 0)
                leaveMenu(0);
        } else if (pressed & SCE_CTRL_CROSS) {
            leaveMenu(selected == menuClose);
        } else if ((pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_PSBUTTON)) || (now & SCE_CTRL_POWER)) {
            leaveMenu(0);
        }
    }
    menuOpen = 0;
    resumeGame();
    return 0;
}

static int processFunction(uint32_t newNid, uint32_t oldNid, void *target) {
    uintptr_t address = 0;
    if (module_get_export_func(KERNEL_PID, "SceProcessmgr", 0xEB1F8EF7, newNid, &address) < 0 &&
        module_get_export_func(KERNEL_PID, "SceProcessmgr", 0x7A69DE86, oldNid, &address) < 0)
        return 0;
    *(uintptr_t *)target = address;
    return address != 0;
}

static void installMenu(void) {
    if (menuWorker >= 0 || !processFunction(0x93B8E785, 0x6AECE4CD, &suspendProcess) ||
        !processFunction(0x6894499C, 0x080CDC59, &resumeProcess))
        return;
    void *memory = NULL;
    menuBlock = ksceKernelAllocMemBlock("horizon_menu", SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_RW,
                                        menuMemory, NULL);
    if (menuBlock < 0 || ksceKernelGetMemBlockBase(menuBlock, &memory) < 0)
        return;
    art = memory;
    backup = (uint32_t *)((char *)memory + menuArtLimit);
    line = (uint32_t *)((char *)backup + backupSize);
    menuRunning = 1;
    menuWorker = ksceKernelCreateThread("horizon_menu", menuWork, 0x3C, 0x2000, 0, 0, NULL);
    if (menuWorker >= 0 && ksceKernelStartThread(menuWorker, 0, NULL) < 0) {
        ksceKernelDeleteThread(menuWorker);
        menuWorker = -1;
    }
}

static int hookFrame(int head, int index, const SceDisplayFrameBuf *frame, int sync) {
    const SceUID pid = ksceKernelGetProcessId();
    const SceInt64 now = ksceKernelGetSystemTimeWide();
    if (index == 0 && pid > 0 && (pid == game || pid == gameGuid)) {
        // Игра закрывается. Если оставить на экране меню, игра нарисует следующий кадр прямо
        // поверх него: это один из ее буферов. Поэтому вместо кадра выводим черный экран.
        if (now < closingUntil)
            frame = NULL;
        if (frame)
            frameAt = now;
    }
    if (hidden) {
        if (now >= until) {
            hidden = launching = 0;
        } else if (pid == shell) {
            // Слой 1 принадлежит оболочке. Без кадра он не показывается.
            if (index == 1) {
                if (!frame && appSince)
                    hidden = launching = 0;
                frame = NULL;
            }
        } else if (index == 0 && frame && pid > 0 && pid != KERNEL_PID &&
                   (launching ? pid != launcher : pid != game && pid != gameGuid)) {
            // Новое приложение уже рисует, его кадры видны под скрытым слоем. Черный экран уйдет, когда
            // оболочка закончит анимацию и сама уберет свой слой, иначе ее хвост мелькнет на экране.
            // Срок нужен на случай, если оболочка этого не сделает.
            if (!appSince)
                appSince = now;
            else if (now - appSince > appSettleUs)
                hidden = launching = 0;
        }
    }
    return TAI_CONTINUE(int, frameRef, head, index, frame, sync);
}

// Звук LiveArea. Кусок не выводим, а ждем столько, сколько он звучал бы: оболочка идет в своем
// темпе. Звук игр и других приложений не трогаем.
static int hookSound(int port, const void *data) {
    if (data && shell && ksceKernelGetProcessId() == shell) {
        const SceInt64 now = ksceKernelGetSystemTimeWide();
        if ((hidden && now < until) || now < quietUntil) {
            const int length = soundConfig ? soundConfig(port, 0) : 0;
            const int rate = soundConfig ? soundConfig(port, 1) : 0;
            unsigned wait = 5333; // 256 отсчетов при 48 кГц.
            if (length > 0 && length <= 65536 && rate >= 8000 && rate <= 48000)
                wait = (unsigned)length * 1000u / ((unsigned)rate / 1000u);
            ksceKernelDelayThread(wait < 100000 ? wait : 100000);
            return 0;
        }
    }
    return TAI_CONTINUE(int, soundRef, port, data);
}

static void installSound(void) {
    uintptr_t address = 0;
    if (soundHook >= 0)
        return;
    if (module_get_export_func(KERNEL_PID, "SceAudio", 0x438BB957, 0x9C8EDAEA, &address) >= 0)
        soundConfig = (int (*)(int, int))address;
    soundHook = taiHookFunctionExportForKernel(KERNEL_PID, &soundRef, "SceAudio", 0x438BB957,
                                               0x02DB3F5F, hookSound);
}

static int installQuiet(SceSize size, void *data) {
    (void)size;
    (void)data;
    installSound();
    return 0;
}

static int gameClosed(SceUID pid, SceProcEventInvokeParam1 *event, int unknown) {
    (void)event;
    (void)unknown;
    if (pid > 0 && (pid == game || pid == gameGuid)) {
        menuOpen = listening = 0;
        suspended = 0;
        closingUntil = 0;
        launching = 0;
        appSince = 0;
        until = ksceKernelGetSystemTimeWide() + limitUs;
        hidden = 1;
    }
    return 0;
}

static const SceProcEventHandler events = {
    .size = sizeof(SceProcEventHandler), .exit = gameClosed, .kill = gameClosed};

static int install(SceSize size, void *data) {
    (void)size;
    (void)data;
    frameHook = taiHookFunctionExportForKernel(KERNEL_PID, &frameRef, "SceDisplay", 0x9FED47AC,
                                               0x16466675, hookFrame);
    if (frameHook >= 0)
        eventHandler = ksceKernelRegisterProcEventHandler("horizon_cover", &events, 0);
    installSound();
    installMenu();
    return 0;
}

static int installHome(SceSize size, void *data) {
    (void)size;
    (void)data;
    installMenu();
    return 0;
}

// Стек системного вызова мал, поэтому установку выполняет отдельный поток.
static void runInstall(SceKernelThreadEntry entry) {
    SceUID thread = ksceKernelCreateThread("horizon_cover", entry, 0x40, 0x2000, 0, 0, NULL);
    if (thread < 0)
        return;
    if (ksceKernelStartThread(thread, 0, NULL) >= 0)
        ksceKernelWaitThreadEnd(thread, NULL, NULL);
    ksceKernelDeleteThread(thread);
}

static void clear(void) {
    menuOpen = listening = artReady = 0;
    closeChosen = menuFailed = 0;
    closingUntil = frameAt = 0;
    resumeGame();
    game = gameGuid = 0;
    // Плагин возврата замечает игру, пока она еще запускается: черный экран не прерываем.
    if (!launching)
        hidden = 0;
}

int horizonCoverArm(int pid, int limitMs) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    const SceUID caller = ksceKernelGetProcessId();
    if (!shell)
        shell = caller;
    if (caller == shell && pid > 0 && limitMs > 0) {
        if (frameHook < 0)
            runInstall(install);
        if (frameHook >= 0 && eventHandler >= 0) {
            clear();
            limitUs = (SceInt64)(limitMs < maxLimitMs ? limitMs : maxLimitMs) * 1000;
            const SceUID guid = kscePUIDtoGUID(caller, pid);
            gameGuid = guid > 0 ? guid : 0;
            game = pid;
            result = 0;
        }
    }
    EXIT_SYSCALL(state);
    return result;
}

int horizonCoverOff(void) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    if (shell && ksceKernelGetProcessId() == shell) {
        launching = 0;
        clear();
        result = 0;
    }
    EXIT_SYSCALL(state);
    return result;
}

int horizonMenuLoad(const void *source, int size) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    if (shell && ksceKernelGetProcessId() == shell && menuWorker >= 0 && !listening && !menuOpen &&
        size >= (int)sizeof *art && size <= menuArtLimit) {
        artReady = 0;
        result = ksceKernelCopyFromUser(art, source, size);
        if (result >= 0) {
            artReady = menuArtValid(art, size);
            result = artReady ? 0 : -5;
        }
    }
    EXIT_SYSCALL(state);
    return result;
}

int horizonMenuStatus(const void *source) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    if (shell && ksceKernelGetProcessId() == shell) {
        MenuStatus next;
        result = ksceKernelCopyFromUser(&next, source, sizeof next);
        if (result >= 0)
            status = next;
    }
    EXIT_SYSCALL(state);
    return result;
}

int horizonMenuPoll(int listen) {
    int state, result = 0;
    ENTER_SYSCALL(state);
    if (shell && ksceKernelGetProcessId() == shell && artReady) {
        if (menuFailed) {
            menuFailed = 0;
            listen = 0;
            result |= horizonMenuFailed;
        }
        listening = listen != 0;
        if (ksceKernelGetSystemTimeWide() - frameAt < frontUs)
            result |= horizonMenuFront;
        if (menuOpen)
            result |= horizonMenuOpen;
        if (__atomic_exchange_n(&closeChosen, 0, __ATOMIC_ACQ_REL))
            result |= horizonMenuClose;
    }
    EXIT_SYSCALL(state);
    return result;
}

int horizonMenuError(void) {
    return menuErrorCode;
}

int horizonHomePoll(void) {
    int state, result = 0;
    ENTER_SYSCALL(state);
    homeCaller = ksceKernelGetProcessId();
    homeSeenAt = ksceKernelGetSystemTimeWide();
    if (home && (homeCaller == home || homeCaller == homeGuid))
        result = __atomic_exchange_n(&homePressed, 0, __ATOMIC_ACQ_REL);
    EXIT_SYSCALL(state);
    return result;
}

int horizonHomeListen(int pid, int listen) {
    static int tried;
    int state, result = 0;
    ENTER_SYSCALL(state);
    const SceUID caller = ksceKernelGetProcessId();
    if (!shell)
        shell = caller;
    if (caller == shell) {
        if (pid != home) {
            homeListening = homePressed = 0;
            homeGuid = pid > 0 ? kscePUIDtoGUID(caller, pid) : 0;
            home = pid;
        }
        if (home && !tried) {
            tried = 1;
            runInstall(installHome);
        }
        result = home && menuWorker >= 0 && (homeCaller == home || homeCaller == homeGuid) &&
                 ksceKernelGetSystemTimeWide() - homeSeenAt < homeAliveUs;
        homeListening = result && listen;
        if (!homeListening)
            homePressed = 0;
    }
    EXIT_SYSCALL(state);
    return result;
}

int horizonLaunchCover(int limitMs) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    const SceUID caller = ksceKernelGetProcessId();
    if (home && (caller == home || caller == homeGuid)) {
        if (limitMs > 0) {
            if (frameHook < 0)
                runInstall(install);
            if (frameHook >= 0) {
                hidden = 0;
                launcher = caller;
                appSince = 0;
                until = ksceKernelGetSystemTimeWide() +
                        (SceInt64)(limitMs < maxLimitMs ? limitMs : maxLimitMs) * 1000;
                launching = 1;
                hidden = 1;
                result = 0;
            }
        } else {
            launching = hidden = 0;
            result = 0;
        }
    }
    EXIT_SYSCALL(state);
    return result;
}

int horizonQuiet(int limitMs) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    const SceUID caller = ksceKernelGetProcessId();
    if (!shell)
        shell = caller;
    if (caller == shell) {
        if (limitMs > 0 && soundHook < 0)
            runInstall(installQuiet);
        if (limitMs > maxQuietMs)
            limitMs = maxQuietMs;
        quietUntil = limitMs > 0 ? ksceKernelGetSystemTimeWide() + (SceInt64)limitMs * 1000 : 0;
        result = soundHook < 0 ? soundHook : 0;
    }
    EXIT_SYSCALL(state);
    return result;
}

void _start() __attribute__((weak, alias("module_start")));
int module_start(SceSize size, const void *data) {
    (void)size;
    (void)data;
    return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize size, const void *data) {
    (void)size;
    (void)data;
    homeListening = launching = 0;
    clear();
    if (menuWorker >= 0) {
        menuRunning = 0;
        ksceKernelWaitThreadEnd(menuWorker, NULL, NULL);
        ksceKernelDeleteThread(menuWorker);
    }
    if (menuBlock >= 0)
        ksceKernelFreeMemBlock(menuBlock);
    if (eventHandler >= 0)
        ksceKernelUnregisterProcEventHandler(eventHandler);
    if (frameHook >= 0)
        taiHookReleaseForKernel(frameHook, frameRef);
    if (soundHook >= 0)
        taiHookReleaseForKernel(soundHook, soundRef);
    return SCE_KERNEL_STOP_SUCCESS;
}
