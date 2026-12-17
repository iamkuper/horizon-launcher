// Системные вызовы модуля ядра HorizonCover.
#ifndef HORIZON_COVER_H
#define HORIZON_COVER_H
// Следит за игрой: после ее закрытия слой LiveArea скрыт не дольше limitMs.
int horizonCoverArm(int pid, int limitMs);
// Сразу возвращает LiveArea и перестает следить.
int horizonCoverOff(void);
#endif
