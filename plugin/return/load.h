// Нагрузка ядер процессора. Система отдает время простоя каждого ядра с включения приставки,
// нагрузка - остаток от прошедшего времени. Без системных вызовов: tests/return_logic.c.
#ifndef HORIZON_LOAD_H
#define HORIZON_LOAD_H
#include <stdint.h>

// Среднее за столько же, сколько FPS в меню: десять отрезков по секунде.
enum { loadCores = 4, loadParts = 10, loadPartUs = 1000000, loadGapUs = 3000000 };
typedef struct {
    int64_t at;                             // Начало отрезка, 0: ждем первый замер.
    uint64_t idle[loadCores];
    uint8_t parts[loadParts][loadCores];
    int count, next;
} CoreLoad;

// Перерыв: меню, сон, свернутая игра. Начатый отрезок не считаем.
static inline void loadPause(CoreLoad *l) {
    l->at = 0;
}

// Пора ли снимать показания.
static inline int loadDue(const CoreLoad *l, int64_t now) {
    return !l->at || now < l->at || now - l->at >= loadPartUs;
}

static inline void loadSample(CoreLoad *l, int64_t now, const uint64_t *idle) {
    const int64_t passed = now - l->at;
    if (l->at && passed > 0 && passed < loadGapUs) {
        for (int i = 0; i < loadCores; i++) {
            const int64_t free = (int64_t)(idle[i] - l->idle[i]) * 100 / passed;
            l->parts[l->next][i] = (uint8_t)(free < 0 ? 100 : free > 100 ? 0 : 100 - free);
        }
        l->next = (l->next + 1) % loadParts;
        l->count += l->count < loadParts;
    }
    l->at = now;
    for (int i = 0; i < loadCores; i++)
        l->idle[i] = idle[i];
}

// Три ядра игр в сумме за последний отрезок. Четвертое занято системой.
static inline int loadBusy(const CoreLoad *l) {
    const uint8_t *last = l->parts[(l->next + loadParts - 1) % loadParts];
    return l->count ? last[0] + last[1] + last[2] : -1;
}

// Самое занятое из них.
static inline int loadPeak(const CoreLoad *l) {
    const uint8_t *last = l->parts[(l->next + loadParts - 1) % loadParts];
    const int two = last[0] > last[1] ? last[0] : last[1];
    return l->count ? (two > last[2] ? two : last[2]) : -1;
}

// Средняя нагрузка ядра в процентах или -1, если замеров еще нет.
static inline int loadAverage(const CoreLoad *l, int core) {
    int sum = 0;
    for (int i = 0; i < l->count; i++)
        sum += l->parts[i][core];
    return l->count ? (sum + l->count / 2) / l->count : -1;
}
#endif
