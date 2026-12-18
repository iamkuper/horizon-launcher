// Системные вызовы модуля ядра HorizonCover.
#ifndef HORIZON_COVER_H
#define HORIZON_COVER_H
// Следит за игрой: после ее закрытия слой LiveArea скрыт не дольше limitMs.
int horizonCoverArm(int pid, int limitMs);
// Сразу возвращает LiveArea и перестает следить.
int horizonCoverOff(void);

// Меню поверх игры, за которой следит horizonCoverArm. Формат картинок в menu.h.
enum {
    horizonMenuFront = 1,  // Игра на экране: выводила кадр недавно.
    horizonMenuOpen = 2,   // Меню открыто, игра приостановлена.
    horizonMenuClose = 4,  // Выбрано «Закрыть игру». Приходит один раз.
    horizonMenuFailed = 8  // Открыть не удалось, причину вернет horizonMenuError. Один раз.
};
int horizonMenuLoad(const void *art, int size);
int horizonMenuStatus(const void *status);
// listen разрешает открывать меню коротким нажатием PS.
int horizonMenuPoll(int listen);
int horizonMenuError(void);

// Библиотека HorizonHome: кнопка PS внутри самого Horizon.
// Horizon вызывает постоянно. 1 - PS коротко нажали, пора на главную страницу.
int horizonHomePoll(void);
// Вызывает плагин возврата. 1 - Horizon с этим номером недавно отвечал. listen разрешает ловить PS.
int horizonHomeListen(int pid, int listen);

// Библиотека HorizonLaunch, отдельная, чтобы Horizon работал и с прежним плагином.
// Horizon вызывает перед запуском игры: LiveArea скрыта до ее первых кадров, но не дольше limitMs.
// 0 отменяет, если запуск не удался.
int horizonLaunchCover(int limitMs);
// Вызывает плагин возврата при включении приставки: LiveArea и ее звук скрыты до первых кадров
// Horizon, но не дольше limitMs. Отменяет horizonCoverOff.
int horizonBootCover(int limitMs);
// Вызывает плагин возврата. Игра из horizonCoverArm: 1 - процесс жив, 0 - завершился,
// -1 - неизвестно. Список приложений оболочки вокруг сна ее теряет, а ядро знает точно.
int horizonGameAlive(void);
// Вызывает плагин возврата после horizonCoverArm. mode из clock.h. Возвращает доступный предел в МГц
// или -1, если частоту менять нельзя. Действует, только пока игра на экране.
int horizonClockMode(int mode);
// Для журнала: средний FPS, частота, всего кадров, сколько придержано, есть ли ожидание экрана,
// выбранный режим: его меняют и в меню поверх игры.
enum { horizonInfoFps, horizonInfoMhz, horizonInfoFrames, horizonInfoHeld, horizonInfoScreen,
       horizonInfoMode, horizonInfoRepeated,
       horizonInfoSpare, horizonInfoGoal, // Запас в процентах и кадры x10, с которыми плагин смирился.
       // Итог адаптивного режима: просадки, смены частоты и окна измерения на каждой ступени.
       horizonInfoLevel, // Ступень из clock.h прямо сейчас.
       horizonInfoGpu,   // Поднята ли графика прямо сейчас.
       horizonInfoGpuWindows, horizonInfoUselessCpu, horizonInfoUselessGpu, // Сколько раз не помогло.
       horizonInfoLows, horizonInfoChanges, horizonInfoLevels };
int horizonClockInfo(int what);
// Нагрузка трех ядер игр в сумме и самого занятого, %. Вызывает плагин возврата раз в секунду, пока игра на экране.
int horizonCoreLoad(int busy, int peak);

// Подключен ли вызов. Если модуля ядра нет или он прежний, обращение к его функции роняет приложение,
// поэтому сначала ищем в ней команду системного вызова: movw r12, #номер; svc 0; bx lr.
static inline int horizonLinked(const void *function) {
    const volatile unsigned *code = (const volatile unsigned *)((unsigned long)function & ~3ul);
    return code[1] == 0xEF000000u;
}
#endif
