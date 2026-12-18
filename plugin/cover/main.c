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

#include "clock.h"
#include "cover.h"
#include "menu.h"

enum { maxLimitMs = 10000, appSettleUs = 4000000 };

static tai_hook_ref_t frameRef, soundRef;
static SceUID soundHook = -1;
static int (*soundConfig)(int port, int type);
static SceUID frameHook = -1, eventHandler = -1;
static volatile SceUID shell, game, gameGuid;
static volatile int gameExited;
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
    sleepLimitUs = 5000000,  // Столько ждем сна после кнопки питания, потом возвращаем картинку.
    clockQuietUs = 3000000,
    clockCheckUs = 500000,
    coreFreshUs = 2500000,
    clockMenuMhz = 111,      // Процессор, пока открыто меню поверх игры.
    clockAliveUs = 1000000,  // Без новых кадров столько частоту еще держим.
    powerHoldUs = 1500000,   // Дольше: это меню выключения, а не сон.
    homeAliveUs = 3000000,   // Horizon молчит дольше: он занят или завис, PS отдаем системе.
    suspendStatus = 0x1C
};
// Функции SceProcessmgr: номера отличаются в прошивках до 3.60 и после.
int module_get_offset(SceUID pid, SceUID module, int segment, size_t offset, uintptr_t *address);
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
static volatile SceInt64 sleepingUntil; // Меню закрыла кнопка питания: до сна вместо игры черный экран.
static volatile SceUID home, homeGuid, homeCaller;
static volatile SceInt64 homeSeenAt;
static volatile int homeListening, homePressed;
static MenuStatus status;
static MenuFps fps;
static int (*cpuClock)(void);
static int cpuMhz;
static volatile int mhzNow; // Частота при последнем опросе: на каждом кадре систему не спрашиваем.
// Частота процессора в игре. clockBase - какой она была до нас, 0: сейчас не управляем.
static int (*setCpuClock)(int mhz);
static int (*waitScreen)(void); // Ждет обновления экрана.
static volatile SceInt64 freshAt; // Последний новый кадр. frameAt считает и повторы.
static volatile uint32_t framesRepeated;
static volatile int corePeak, coreBusy;      // Нагрузка ядер игр, время ниже: старым данным не верим.
static volatile SceInt64 coreBusyAt;
static volatile int clockSpare; // Запас в последнем окне измерения.
static volatile uint32_t framesHeld, heldUs; // Сколько кадров и времени придержано.
static int (*setCpuMultiplier)(int multiplier, int divider);
static volatile uint32_t *clockRegisters; // Множитель и делитель процессора.
static uint32_t *clockSaved; // Частота и множитель, которые помнит ScePower.
static GameClock gameClock;
static volatile int clockMode, clockReset;
static volatile SceInt64 clockQuietUntil;
static volatile uint32_t frameCount;
// Графика и шина на верхних ступенях. graphicsBase[0]: 0, если не подняты.
enum { graphicsMhz = 222, busMhz = 222, xbarMhz = 166 };
static int (*getGraphics)(int *a, int *b), (*setGraphics)(int a, int b);
static int (*getBus)(void), (*setBus)(int mhz), (*getXbar)(void), (*setXbar)(int mhz);
static int graphicsBase[4];
static SceUID clockBlock = -1;
static int clockBase, clockSet, clockRefused;
static int clockBeforeMenu, graphicsBeforeMenu; // Частоты игры, пока открыто меню.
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
    menuPanel(&panel, art, selected, clockMode);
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
    MenuStatus shown = status;
    shown.fps = menuFpsAverage(&fps);
    shown.mhz = cpuMhz;
    menuLayout(&places, art, &shown);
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
    cpuMhz = menuMhzAverage(&fps);
    if (!cpuMhz && cpuClock)
        cpuMhz = cpuClock(); // Первая секунда игры.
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

// Закрашивает меню до того, как игра продолжится: иначе перед сном видно, как оно закрывается.
static void drawBlack(void) {
    for (unsigned x = 0; x < screen.width; x++)
        line[x] = 0xFF000000;
    for (int y = 0; y < (int)screen.height; y++)
        if (copyRow(y, 0, screen.width, 1) < 0)
            return;
}

// Приставка проснулась: игра снова видна с первого своего кадра.
static int powerWatched;
static int powerEvent(int resume, int event, void *args, void *data) {
    (void)event;
    (void)args;
    (void)data;
    if (resume)
        sleepingUntil = 0;
    // Вокруг сна частотой распоряжается только система.
    clockQuietUntil = ksceKernelGetSystemTimeWide() + clockQuietUs;
    return 0;
}

static void clockLeaveMenu(void);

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
    fps.last = 0; // Время в меню в средний FPS не входит, даже короткое.
    clockLeaveMenu();
    menuOpen = 0;
    resumeGame();
}

// 500 МГц - разгон: система ставит 444, дальше меняем множитель в регистрах, как Lolita500.
// Запасной путь - системная функция, как в PSVshell.
static void applyClock(int mhz) {
    if (mhz <= 444) {
        setCpuClock(mhz);
        return;
    }
    setCpuClock(444);
    ksceKernelDelayThread(10000);
    if (clockSaved[0] != 444)
        return;
    if (clockRegisters) {
        clockRegisters[0] = 15;
        clockRegisters[1] = 0;
    } else {
        setCpuMultiplier(15, 16);
    }
    // Иначе система не узнает о разгоне и не вернет множитель при следующей установке.
    clockSaved[0] = 500;
    clockSaved[1] = 15;
}

static void boostGraphics(int on) {
    int a = 0, b = 0;
    if (!setXbar || getGraphics(&a, &b) < 0)
        return;
    const int bus = getBus(), xbar = getXbar();
    if (on) {
        if (!graphicsBase[0]) {
            if (a <= 0 || b <= 0 || bus <= 0 || xbar <= 0)
                return;
            graphicsBase[0] = a;
            graphicsBase[1] = b;
            graphicsBase[2] = bus;
            graphicsBase[3] = xbar;
        }
        if (bus != busMhz)
            setBus(busMhz);
        if (a != graphicsMhz || b != graphicsMhz)
            setGraphics(graphicsMhz, graphicsMhz);
        if (xbar != xbarMhz)
            setXbar(xbarMhz);
    } else if (graphicsBase[0]) {
        // Возвращаем только то, что осталось нашим: остальное уже поменяли игра или Horizon.
        if (a == graphicsMhz && b == graphicsMhz)
            setGraphics(graphicsBase[0], graphicsBase[1]);
        if (xbar == xbarMhz)
            setXbar(graphicsBase[3]);
        if (bus == busMhz)
            setBus(graphicsBase[2]);
        graphicsBase[0] = 0;
    }
}

static void clockStop(void) {
    if (graphicsBase[0])
        boostGraphics(0);
    // Чужую частоту не трогаем: ее мог поставить уже Horizon.
    if (clockBase > 0 && cpuClock() == clockSet)
        applyClock(clockBase);
    clockBase = clockBeforeMenu = 0;
}

// Под меню игра стоит, и ее частота не нужна. Меню рисуется редко и небольшой областью.
static void clockEnterMenu(void) {
    // Частоту держит не Horizon или она и так низкая: не вмешиваемся.
    if (clockBeforeMenu || clockBase <= 0 || clockSet <= clockMenuMhz || cpuClock() != clockSet)
        return;
    clockBeforeMenu = clockSet;
    graphicsBeforeMenu = graphicsBase[0] != 0;
    if (graphicsBeforeMenu)
        boostGraphics(0);
    applyClock(clockMenuMhz);
    clockSet = clockMenuMhz;
}

// Возвращает частоты до продолжения игры, чтобы первые кадры не вышли медленными.
static void clockLeaveMenu(void) {
    if (!clockBeforeMenu)
        return;
    if (!clockMode) { // В меню выбрали "Отключено".
        clockStop();
        return;
    }
    const int before = clockBeforeMenu;
    clockBeforeMenu = 0;
    if (cpuClock() != clockSet) // Частоту уже поменял кто-то другой.
        return;
    applyClock(before);
    clockSet = before;
    if (graphicsBeforeMenu)
        boostGraphics(1);
    // Кадров не было, только пока игра стояла. Иначе частота на миг сбросится до исходной.
    frameAt = ksceKernelGetSystemTimeWide();
}

static void clockStep(SceInt64 now) {
    static SceInt64 windowAt, checkAt;
    static uint32_t windowFrames, windowHeld;
    if (!setCpuClock)
        return;
    const int mode = clockMode;
    if (now < clockQuietUntil || now < sleepingUntil) {
        // Прежние частоты помним: после сна могла остаться наша.
        checkAt = 0;
        windowAt = 0;
        return;
    }
    if (menuOpen) { // Подбор продолжится с того же места.
        windowAt = 0;
        clockEnterMenu();
        return;
    }
    if (!mode || !game || gameExited || now - frameAt > clockAliveUs || now < closingUntil) {
        clockStop();
        windowAt = 0;
        return;
    }
    const int top = clockSaved ? gameClockLevels - 1 : gameClockLevels - 2;
    const int fixed = mode == gameClock500 ? gameClockMhz[top] : mode == gameClock444 ? 444 : 0;
    const int target = mode == gameClock30 ? 30 : 60;
    if (clockReset) {
        clockReset = 0;
        clockRefused = 0;
        gameClockInit(&gameClock, target, top);
        windowAt = 0;
    }
    if (clockRefused > 5)
        return;
    if (!fixed) {
        // Считаем от кадра до кадра, а не от опроса до опроса: иначе один кадр теряется на границе.
        uint32_t count;
        SceInt64 at;
        do {
            count = frameCount;
            at = freshAt;
        } while (count != frameCount);
        if (!windowAt) {
            gameClockPause(&gameClock);
            windowAt = at;
            windowFrames = count;
            windowHeld = heldUs;
        } else if (at - windowAt >= gameClockWindowUs(target)) {
            const uint32_t ms = (uint32_t)((at - windowAt) / 1000), held = heldUs;
            const uint32_t spare = (held - windowHeld) / 10 / ms;
            clockSpare = spare < 100 ? (int)spare : 100;
            const int known = coreBusyAt && now - coreBusyAt < coreFreshUs;
            gameClock.busy = known ? coreBusy : -1;
            gameClock.peak = known ? corePeak : -1;
            gameClockWindow(&gameClock, now, (int)((count - windowFrames) * 10000u / ms),
                            clockSpare);
            windowHeld = held;
            windowAt = at;
            windowFrames = count;
        }
    }
    const int wanted = fixed ? fixed : gameClockMhz[gameClock.level];
    const int graphics = fixed ? fixed > 444 : gameClock.gpu;
    if (clockBase && wanted == clockSet && graphics == (graphicsBase[0] != 0) && now < checkAt)
        return;
    checkAt = now + clockCheckUs;
    const int current = cpuClock();
    if (!clockBase)
        clockBase = current > 0 ? current : 333;
    clockSet = wanted;
    if (graphics || graphicsBase[0])
        boostGraphics(graphics);
    if (current == wanted)
        return;
    applyClock(wanted);
    // Другой плагин разгона держит свою частоту: не спорим.
    clockRefused = cpuClock() == wanted ? 0 : clockRefused + 1;
}

static void chooseClock(int mode);

static int menuWork(SceSize size, void *data) {
    (void)size;
    (void)data;
    uint32_t last = ~0u;
    SceInt64 pressedAt = 0, tickAt = 0, powerAt = 0;
    while (menuRunning) {
        ksceKernelDelayThread(listening || menuOpen || homeListening ? pollUs : idleUs);
        clockStep(ksceKernelGetSystemTimeWide());
        if (cpuClock && !menuOpen)
            mhzNow = cpuClock();
        if (!listening && !menuOpen && !homeListening) {
            last = ~0u;
            pressedAt = 0;
            continue;
        }
        const uint32_t now = buttonsNow(), pressed = now & ~last;
        const SceInt64 time = ksceKernelGetSystemTimeWide();
        const int released = (last & ~now & SCE_CTRL_PSBUTTON) != 0;
        last = now;
        // Перед сном возвращаем обычную частоту: засыпать на разгоне ни к чему.
        if (pressed & SCE_CTRL_POWER) {
            clockQuietUntil = time + clockQuietUs;
            clockStop();
        }
        if (sleepingUntil && (now & SCE_CTRL_POWER) && time - powerAt > powerHoldUs)
            sleepingUntil = 0;
        if (!menuOpen) {
            if (pressed & SCE_CTRL_PSBUTTON)
                pressedAt = time;
            if (released && pressedAt) {
                const int brief = time - pressedAt < shortPressUs;
                pressedAt = 0;
                if (brief && homeListening)
                    homePressed = 1;
                else if (brief && listening && artReady && time >= sleepingUntil &&
                         time - frameAt < frontUs)
                    openMenu();
            }
            continue;
        }
        // Приостановленная игра не должна встретить автоматический сон.
        if (time - tickAt > 1000000) {
            tickAt = time;
            ksceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
        }
        if (now & SCE_CTRL_POWER) {
            powerAt = time;
            sleepingUntil = time + sleepLimitUs;
            drawBlack();
            leaveMenu(0);
        } else if (pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) {
            selected = (selected + (pressed & SCE_CTRL_DOWN ? 1 : menuItems - 1)) % menuItems;
            if (drawPanel() < 0)
                leaveMenu(0);
        } else if (selected == menuClock &&
                   (pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_CROSS))) {
            // Частота сменится, когда игра продолжится.
            chooseClock((clockMode + (pressed & SCE_CTRL_LEFT ? gameClockModes - 1 : 1)) %
                        gameClockModes);
            if (drawPanel() < 0)
                leaveMenu(0);
        } else if (pressed & SCE_CTRL_CROSS) {
            leaveMenu(selected == menuClose);
        } else if (pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_PSBUTTON)) {
            leaveMenu(0);
        }
    }
    menuOpen = 0;
    resumeGame();
    if (setCpuClock)
        clockStop();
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

static void findClock(void) {
    uintptr_t address = 0;
    if (module_get_export_func(KERNEL_PID, "ScePower", 0x1590166F, 0xABC6F88F, &address) < 0)
        return;
    cpuClock = (int (*)(void))address;
    if (module_get_export_func(KERNEL_PID, "SceDisplay", 0x9FED47AC, 0x984C27E7, &address) >= 0)
        waitScreen = (int (*)(void))address;
    if (module_get_export_func(KERNEL_PID, "ScePower", 0x1590166F, 0x74DB5AE5, &address) >= 0)
        setCpuClock = (int (*)(int))address;
}

// Готовит разгон. Вызывается, только когда он выбран в настройке.
static int installBoost(SceSize size, void *data) {
    (void)size;
    (void)data;
    uintptr_t address = 0;
    // Разгон доступен, только если нашлась функция, а память ScePower выглядит как ожидалось.
    tai_module_info_t info;
    memset(&info, 0, sizeof info);
    info.size = sizeof info;
    if (module_get_export_func(KERNEL_PID, "SceLowio", 0xE692C727, 0xE9D95643, &address) >= 0)
        setCpuMultiplier = (int (*)(int, int))address;
    SceKernelAllocMemBlockKernelOpt place;
    memset(&place, 0, sizeof place);
    place.size = sizeof place;
    place.attr = SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_HAS_PADDR;
    place.paddr = 0xE3103000;
    void *registers = NULL;
    clockBlock = ksceKernelAllocMemBlock("horizon_clock", SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_IO_RW,
                                         0x1000, &place);
    if (clockBlock >= 0 && ksceKernelGetMemBlockBase(clockBlock, &registers) >= 0)
        clockRegisters = registers;
    if (clockRegisters && clockRegisters[0] > 15) // Множитель занимает 4 бита: это не те регистры.
        clockRegisters = NULL;
    if ((clockRegisters || setCpuMultiplier) &&
        taiGetModuleInfoForKernel(KERNEL_PID, "ScePower", &info) >= 0 &&
        module_get_offset(KERNEL_PID, info.modid, 1, 0x41C8, &address) >= 0 && address &&
        (int)*(uint32_t *)address == cpuClock())
        clockSaved = (uint32_t *)address;
    const struct {
        uint32_t nid;
        void *target;
    } calls[] = {{0x475BCC82, &getGraphics}, {0x264C24FC, &setGraphics}, {0x478FE6F5, &getBus},
                 {0xB8D7B3FB, &setBus},      {0x0A750DEE, &getXbar},     {0xA7739DBE, &setXbar}};
    // setXbar последний: он есть, только если нашлись все.
    for (unsigned i = 0; i < sizeof calls / sizeof *calls; i++) {
        if (module_get_export_func(KERNEL_PID, "ScePower", 0x1590166F, calls[i].nid, &address) < 0)
            break;
        *(uintptr_t *)calls[i].target = address;
    }
    return 0;
}

static void installMenu(void) {
    if (menuWorker >= 0 || !processFunction(0x93B8E785, 0x6AECE4CD, &suspendProcess) ||
        !processFunction(0x6894499C, 0x080CDC59, &resumeProcess))
        return;
    // Прямая ссылка на функцию не дала бы модулю загрузиться там, где ее номер другой.
    findClock();
    // Без этого вызова черный экран уйдет по сроку.
    uintptr_t onPower = 0;
    if (!powerWatched &&
        module_get_export_func(KERNEL_PID, "SceSysmem", 0x7290B21C, 0x04C05D10, &onPower) >= 0)
        powerWatched = ((int (*)(const char *, SceSysEventHandler, void *))onPower)(
                           "horizon_cover", powerEvent, NULL) >= 0;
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

// Закрепляет 60 или 30 кадров. Ждет поток игры, который выводит кадр, поэтому лишнего она не рисует.
static void holdFrame(SceInt64 now) {
    static GameCap cap;
    static GamePace pace;
    const int mode = clockMode;
    if ((mode != gameClock30 && mode != gameClock60) || menuOpen || now < clockQuietUntil) {
        cap.last = pace.last = 0;
        return;
    }
    const int period = gameCapPeriodUs(mode == gameClock30 ? 30 : 60);
    if (!gamePaceFast(&pace, now, period)) {
        gameCapShown(&cap, now, period);
        return;
    }
    int screen = waitScreen != NULL;
    const int wait = gameCapWait(&cap, now, period, &screen);
    if (wait) {
        ksceKernelDelayThread(wait);
        if (screen)
            waitScreen(); // Кадр выходит сразу после обновления экрана: шаг получается ровным.
        framesHeld++;
    }
    const SceInt64 shown = ksceKernelGetSystemTimeWide();
    pace.held = (int)(shown - now);
    heldUs += (uint32_t)(shown - now);
    gameCapShown(&cap, shown, period);
}

static int hookFrame(int head, int index, const SceDisplayFrameBuf *frame, int sync) {
    const SceUID pid = ksceKernelGetProcessId();
    const SceInt64 now = ksceKernelGetSystemTimeWide();
    if (index == 0 && pid > 0 && (pid == game || pid == gameGuid)) {
        // Игра закрывается. Если оставить на экране меню, игра нарисует следующий кадр прямо
        // поверх него: это один из ее буферов. Поэтому вместо кадра выводим черный экран.
        if (now < closingUntil)
            frame = NULL;
        if (frame) {
            static GameBuffer buffer;
            const int repeated = gameFrameRepeated(&buffer, frame->base, now);
            frameAt = now;
            if (repeated) {
                framesRepeated++;
            } else {
                freshAt = now;
                frameCount++;
                menuFpsFrame(&fps, now, mhzNow);
            }
            if (now < sleepingUntil)
                frame = NULL;
            else if (!repeated)
                holdFrame(now);
        }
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
        if (hidden && now < until) {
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

static int gameClosed(SceUID pid, SceProcEventInvokeParam1 *event, int unknown) {
    (void)event;
    (void)unknown;
    if (pid > 0 && (pid == game || pid == gameGuid)) {
        gameExited = 1;
        menuOpen = listening = 0;
        suspended = 0;
        closingUntil = sleepingUntil = 0;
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

static void chooseClock(int mode) {
    static int boostTried;
    if (!boostTried && mode != gameClockOff && mode != gameClock444) {
        boostTried = 1;
        runInstall(installBoost);
    }
    clockReset = 1;
    clockMode = mode;
}

static void clear(void) {
    menuOpen = listening = artReady = 0;
    closeChosen = menuFailed = 0;
    closingUntil = sleepingUntil = frameAt = 0;
    resumeGame();
    game = gameGuid = gameExited = clockMode = 0;
    coreBusyAt = 0;
    memset(&fps, 0, sizeof fps);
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

int horizonBootCover(int limitMs) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    const SceUID caller = ksceKernelGetProcessId();
    if (!shell)
        shell = caller;
    if (caller == shell && limitMs > 0) {
        if (frameHook < 0)
            runInstall(install);
        if (frameHook >= 0) {
            clear();
            launching = 0;
            appSince = 0;
            until = ksceKernelGetSystemTimeWide() +
                    (SceInt64)(limitMs < maxLimitMs ? limitMs : maxLimitMs) * 1000;
            hidden = 1;
            result = 0;
        }
    }
    EXIT_SYSCALL(state);
    return result;
}

int horizonGameAlive(void) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    if (shell && ksceKernelGetProcessId() == shell && eventHandler >= 0 && game)
        result = !gameExited;
    EXIT_SYSCALL(state);
    return result;
}

int horizonClockMode(int mode) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    if (shell && ksceKernelGetProcessId() == shell && menuWorker >= 0 && setCpuClock && game &&
        mode >= gameClockOff && mode < gameClockModes) {
        chooseClock(mode);
        result = !clockSaved ? 444 : clockRegisters ? 500 : 501; // 501: регистры недоступны.
    }
    EXIT_SYSCALL(state);
    return result;
}

int horizonCoreLoad(int busy, int peak) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    if (shell && ksceKernelGetProcessId() == shell && busy >= 0 && busy <= 300) {
        coreBusy = busy;
        corePeak = peak;
        coreBusyAt = ksceKernelGetSystemTimeWide();
        result = 0;
    }
    EXIT_SYSCALL(state);
    return result;
}

// Пока меню открыто - то же число, что в нем.
static int mhzShown(void) {
    const int average = menuMhzAverage(&fps);
    return average ? average : mhzNow;
}

int horizonClockInfo(int what) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    if (shell && ksceKernelGetProcessId() == shell)
        result = what == horizonInfoFps      ? menuFpsAverage(&fps)
                 : what == horizonInfoMhz    ? mhzShown()
                 : what == horizonInfoFrames ? (int)frameCount
                 : what == horizonInfoHeld   ? (int)framesHeld
                 : what == horizonInfoMode   ? clockMode
                 : what == horizonInfoRepeated ? (int)framesRepeated
                 : what == horizonInfoSpare    ? clockSpare
                 : what == horizonInfoGoal     ? gameClock.goal
                 : what == horizonInfoLevel    ? gameClock.level
                 : what == horizonInfoGpu      ? graphicsBase[0] != 0
                 : what == horizonInfoGpuWindows ? (int)gameClock.gpuWindows
                 : what == horizonInfoUselessCpu ? (int)gameClock.useless[gameAxisCpu]
                 : what == horizonInfoUselessGpu ? (int)gameClock.useless[gameAxisGpu]
                 : what == horizonInfoLows    ? (int)gameClock.lows
                 : what == horizonInfoChanges ? (int)gameClock.changes
                 : what >= horizonInfoLevels && what < horizonInfoLevels + gameClockLevels
                     ? (int)gameClock.windows[what - horizonInfoLevels]
                 : what == horizonInfoScreen ? waitScreen != NULL
                                             : -1;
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
    // Система вызывает powerEvent при каждом сне: с ним модуль выгружать нельзя.
    if (powerWatched)
        return SCE_KERNEL_STOP_CANCEL;
    homeListening = launching = 0;
    clear();
    if (menuWorker >= 0) {
        menuRunning = 0;
        ksceKernelWaitThreadEnd(menuWorker, NULL, NULL);
        ksceKernelDeleteThread(menuWorker);
    }
    if (menuBlock >= 0)
        ksceKernelFreeMemBlock(menuBlock);
    if (clockBlock >= 0)
        ksceKernelFreeMemBlock(clockBlock);
    if (eventHandler >= 0)
        ksceKernelUnregisterProcEventHandler(eventHandler);
    if (frameHook >= 0)
        taiHookReleaseForKernel(frameHook, frameRef);
    if (soundHook >= 0)
        taiHookReleaseForKernel(soundHook, soundRef);
    return SCE_KERNEL_STOP_SUCCESS;
}
