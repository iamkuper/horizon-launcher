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
#endif
